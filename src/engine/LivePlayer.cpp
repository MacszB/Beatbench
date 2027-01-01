#include "engine/LivePlayer.h"
#include "model/PatternMix.h"
#include "dsp/Oscillator.h"

#include "model/JsValue.h"
#include "model/Project.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <avrt.h>
 #pragma comment (lib, "avrt.lib")
#endif

namespace bb::engine
{
LivePlayer::LivePlayer() : juce::Thread ("Beatbench render-ahead") {}

LivePlayer::~LivePlayer() { release(); }

void LivePlayer::prepare (double sampleRate)
{
    release();
    sr = sampleRate;
    // the basic wavetables at this rate, now rather than on the first note that needs each (about 4 ms
    // each, too long for one quantum at small device buffers)
    for (auto t : { dsp::PeriodicWave::Basic::sine, dsp::PeriodicWave::Basic::square, dsp::PeriodicWave::Basic::sawtooth, dsp::PeriodicWave::Basic::triangle })
        dsp::PeriodicWave::basic (t, sr);
    const int capacity = static_cast<int> (sr * 0.5);
    fifo.setTotalSize (capacity);
    fifo.reset();
    ringL.assign (static_cast<size_t> (capacity), 0.0f);
    ringR.assign (static_cast<size_t> (capacity), 0.0f);

    context = std::make_unique<VoiceContext>();
    context->sampleRate = sr;
    context->random = dsp::JsRandom (1);
    mixer = std::make_unique<Mixer>();
    mixer->prepare (sr, 0.0, context->random);
    context->noise = VoiceContext::makeNoise (sr, context->random);
    scheduler = std::make_unique<Scheduler>();
    voices = std::make_unique<VoiceMixer> (*mixer, *context, model::SoundCatalog::builtIn());
    preview = AscPreview();
    preview.prepare (sr);
    {
        const std::scoped_lock g (pluginLock);
        pluginsChanged = true; // the new voices get the plug-ins too
        fxChanged = true;
    }
    {
        const std::scoped_lock guard (lock);
        projectChanged = ready.isObject();
        pendingProject = ready;
    }
    renderedTime = 0;
    heardTime = 0;
    startThread (juce::Thread::Priority::highest);
}

void LivePlayer::release()
{
    stopThread (2000);
    playing = false;
}

void LivePlayer::setProject (const juce::var& p, bool sameNotes)
{
    // the render thread gets its own copy, made before it has to wait for anything
    copied = sameNotes ? model::copyKeepingNotes (p, copied) : js::deepCopy (p);
    auto next = model::forEngine (copied);
    given.push_back (next);
    {
        const std::scoped_lock guard (lock);
        ready = next;
        pendingProject = next;
        projectChanged = true;
    }
    // (only held here now: nobody else can take one up again, so this needs no lock)
    given.erase (std::remove_if (given.begin(), given.end(), [] (const juce::var& v) { auto* o = v.getObject(); return o == nullptr || o->getReferenceCount() == 1; }), given.end());
}

void LivePlayer::setPlugins (std::shared_ptr<const PluginVoices> p)
{
    const std::scoped_lock g (pluginLock);
    pendingPlugins = std::move (p);
    pluginsChanged = true;
}

void LivePlayer::setFx (std::shared_ptr<const FxChains> fx)
{
    const std::scoped_lock g (pluginLock);
    pendingFx = std::move (fx);
    fxChanged = true;
}

void LivePlayer::setInputStrip (InputFeed* feed, const juce::String& id)
{
    const std::scoped_lock g (pluginLock);
    inFeed = id.isNotEmpty() ? feed : nullptr;
    inStrip = id;
    inPrimed = false;
}

void LivePlayer::play()
{
    const std::scoped_lock guard (lock);
    startRequested = true;
    stopRequested = false;
    playing = true;
    previewWant = false; // playing stops the sidechain preview (A.start)
}

void LivePlayer::seek (double songStep)
{
    const std::scoped_lock guard (lock);
    seekRequested = std::max (0.0, songStep);
}

void LivePlayer::hold()
{
    const std::scoped_lock guard (lock);
    holdRequested = true;
}

void LivePlayer::stop()
{
    const std::scoped_lock guard (lock);
    stopRequested = true;
    startRequested = false;
    playing = false;
}

double LivePlayer::currentStep() const noexcept
{
    // the step at the rendered time, moved back by what is still waiting in the ring buffer
    return stepAtRendered.load() - (renderedTime.load() - heardTime.load()) / stepSeconds.load();
}

void LivePlayer::live (const LiveEvent& e) noexcept
{
    {
        const juce::SpinLock::ScopedLockType g (liveLock);
        if (liveCount < static_cast<int> (liveQueue.size()))
            liveQueue[static_cast<size_t> (liveCount++)] = e;
    }
    notify();
}

void LivePlayer::read (float* const* out, int numOutputs, int numSamples) noexcept
{
    int start1, size1, start2, size2;
    fifo.prepareToRead (numSamples, start1, size1, start2, size2);
    const auto copy = [&] (int from, int count, int to)
    {
        for (int ch = 0; ch < numOutputs; ++ch)
            if (out[ch] != nullptr)
            {
                const auto& src = ch == 0 ? ringL : ringR;
                for (int i = 0; i < count; ++i)
                    out[ch][to + i] += src[static_cast<size_t> (from + i)];
            }
    };
    copy (start1, size1, 0);
    copy (start2, size2, size1);
    if (size1 + size2 < numSamples && heardTime.load() > .5) // (not while it starts up)
        shortReads.fetch_add (1);
    fifo.finishedRead (size1 + size2);
    heardTime = heardTime.load() + (size1 + size2) / sr;
    // room in the ring now: the renderer refills it at once instead of when its 2 ms wait ends (on a PC
    // with Windows' default 15.6 ms timer that wait can last 15 ms, longer than the margin: gaps)
    notify();
}

void LivePlayer::run()
{
    // tiny numbers near zero (the tails of reverbs, filters and releases as they fade) are many times slower
    // on many CPUs, laptops' especially: flushed to zero (inaudible), so a fading note can't spike the renderer
    juce::FloatVectorOperations::disableDenormalisedNumberSupport (true);
   #if JUCE_WINDOWS
    // Windows' "Pro Audio" scheduling class (MMCSS): the renderer is treated as a real-time audio thread,
    // so a laptop's power saving or slow cores don't hold it up (a held-up renderer is heard as gaps)
    DWORD taskIndex = 0;
    const HANDLE mmcss = AvSetMmThreadCharacteristicsW (L"Pro Audio", &taskIndex);
    {
        // never slowed down to save power (Windows' "efficiency mode" / EcoQoS on laptops): a throttled
        // renderer can't keep up and the sound turns crunchy
        THREAD_POWER_THROTTLING_STATE power {};
        power.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
        power.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
        power.StateMask = 0;
        SetThreadInformation (GetCurrentThread(), ThreadPowerThrottling, &power, sizeof (power));
    }
   #endif
    while (! threadShouldExit())
    {
        const double buffered = fifo.getNumReady() / sr;
        if (buffered < ahead.load() && fifo.getFreeSpace() >= dsp::quantum)
        {
            const auto t0 = juce::Time::getHighResolutionTicks();
            renderOne();
            if (! idle.load())
            {
                const float load = static_cast<float> (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * sr / dsp::quantum);
                loadAvg = loadAvg.load() * .98f + load * .02f;
                if (load > loadPeak.load())
                    loadPeak = load;
            }
        }
        else
            wait (2);
    }
   #if JUCE_WINDOWS
    if (mmcss != nullptr)
        AvRevertMmThreadCharacteristics (mmcss);
   #endif
}

void LivePlayer::renderOne()
{
    const double now = mixer->time();
    {
        const std::scoped_lock guard (lock);
        if (projectChanged)
        {
            projectChanged = false;
            scheduler->setProject (pendingProject);
            voices->setProject (pendingProject);
            mixer->sync (pendingProject, now, transport.isPlaying());
            stepSeconds = model::stepSec (pendingProject);
            silentQuanta = 0; // after an edit the mixer runs (and listens) again before it may idle
        }
        if (startRequested)
        {
            startRequested = false;
            // A.start: strips' duck gains back at base, the transport from the start marker
            if (const auto* channels = js::get (scheduler->project(), "channels").getArray())
                for (auto& c : *channels)
                    if (auto* s = mixer->findStrip (js::get (c, "id").toString()))
                        s->dk.setTargetAtTime (static_cast<float> (s->base()), now, .02);
            voices->markFresh();
            transport.start (*scheduler, now);
        }
        if ((seekRequested >= 0 || holdRequested) && ! stopRequested && transport.isPlaying())
        {
            if (seekRequested >= 0)
                transport.seek (*scheduler, seekRequested, now);
            else
                transport.hold();
            voices->dropPending(); // what was scheduled ahead from the old place
            voices->cutSong (mixer->time()); // and what sounds from there; vocals start partway in at the new one
        }
        seekRequested = -1;
        holdRequested = false;
        if (stopRequested)
        {
            stopRequested = false;
            transport.stop();
            voices->dropPending(); // notes not started yet; sounding ones ring out (A.pause)
            voices->stopSamplers (mixer->time()); // long samples stop (audio.js stopSmp)
            voices->stopGlides (mixer->time());
            voices->stopPlugins (mixer->time());  // plug-in instruments let go
            voices->stopClips (mixer->time());
        }
    }

    if (const int b = ascBypass.load(); b != ascBypassWas)
    {
        ascBypassWas = b;
        mixer->setAscBypass (b != 0);
    }
    // live notes that came in since the last quantum
    bool liveCame = false;
    {
        std::array<LiveEvent, 256> got;
        int n = 0;
        {
            const juce::SpinLock::ScopedLockType g (liveLock);
            n = liveCount;
            std::copy (liveQueue.begin(), liveQueue.begin() + n, got.begin());
            liveCount = 0;
        }
        liveCame = n > 0;
        for (int i = 0; i < n; ++i)
        {
            const auto& e = got[static_cast<size_t> (i)];
            if (e.type == LiveEvent::panic)
                voices->livePanic (now);
            else if (e.type == LiveEvent::noteOff)
                voices->liveOff (e.key, now);
            else if (e.type == LiveEvent::bend)
                voices->liveBend (e.key, e.cents);
            else if (const auto ch = model::chan (scheduler->project(), model::stripIn (scheduler->project(), juce::String (e.channel))); js::truthy (ch))
                voices->liveOn (ch, e.note, e.velocity, e.key, now);
        }
    }

    // schedule the steps that start before the end of this quantum (plus a little), then render it
    const double qEnd = now + dsp::quantum / sr;
    if (transport.isPlaying())
    {
        transport.metronome = metro.load();
        transport.metroAccent = metroAccent.load();
        voices->clickKind = metroKind.load();
        voices->clickVolume = metroVol.load();
        transport.tick (*scheduler, now, qEnd - now + 0.005, *voices);
    }

    {
        // the channels' plug-ins, when the app made new ones
        const std::scoped_lock g (pluginLock);
        if (pluginsChanged)
        {
            voices->setPlugins (pendingPlugins);
            pluginsChanged = false;
            hasPlugins = (pendingPlugins != nullptr && ! pendingPlugins->empty()) || (pendingFx != nullptr && ! pendingFx->empty());
            silentQuanta = 0;
        }
        if (fxChanged)
        {
            voices->dropParamChanges();
            mixer->setFx (pendingFx);
            fxChanged = false;
            hasPlugins = (pendingPlugins != nullptr && ! pendingPlugins->empty()) || (pendingFx != nullptr && ! pendingFx->empty());
            silentQuanta = 0; // (an effect may make sound of its own)
        }
    }
    bool feeding = false;
    {
        // an armed audio track: the input that came in, through its strip. About 512 samples are kept in
        // hand, so device blocks that don't line up with quanta never leave a gap; when it runs dry it
        // waits for them again.
        const std::scoped_lock g (pluginLock);
        feeding = inFeed != nullptr;
        if (inFeed != nullptr)
        {
            auto& f = inFeed->fifo;
            if (f.getNumReady() > 4096)
            {
                int s1, n1, s2, n2; // far behind (the device stopped a while): catch up
                f.prepareToRead (f.getNumReady() - 512, s1, n1, s2, n2);
                f.finishedRead (n1 + n2);
            }
            if (! inPrimed && f.getNumReady() >= 512)
                inPrimed = true;
            if (inPrimed)
            {
                if (f.getNumReady() < dsp::quantum)
                    inPrimed = false;
                else if (auto* st = mixer->findStrip (inStrip))
                {
                    int s1, n1, s2, n2;
                    f.prepareToRead (dsp::quantum, s1, n1, s2, n2);
                    for (int i = 0; i < n1; ++i)
                    {
                        st->input.l[i] += inFeed->l[static_cast<size_t> (s1 + i)];
                        st->input.r[i] += inFeed->r[static_cast<size_t> (s1 + i)];
                    }
                    for (int i = 0; i < n2; ++i)
                    {
                        st->input.l[n1 + i] += inFeed->l[static_cast<size_t> (s2 + i)];
                        st->input.r[n1 + i] += inFeed->r[static_cast<size_t> (s2 + i)];
                    }
                    f.finishedRead (n1 + n2);
                }
                else
                {
                    int s1, n1, s2, n2;
                    f.prepareToRead (dsp::quantum, s1, n1, s2, n2);
                    f.finishedRead (n1 + n2);
                }
            }
        }
    }
    // the sidechain preview: while stopped and asked for, into the master bus
    {
        const bool want = previewWant.load() && ! transport.isPlaying();
        if (want && preview.stopped())
            preview.start (now);
        else if (! want && ! preview.stopped())
            preview.stop (now);
        if (preview.active())
            preview.render (mixer->clickInput(), dsp::quantum, now, scheduler->project(), ascBypass.load() != 0);
        previewOn = preview.active() && ! preview.stopped();
    }

    if (hasPlugins)
        mixer->song = transport.at (scheduler->project(), now); // (they keep time with it)
    float l[dsp::quantum] {}, r[dsp::quantum] {};
    float* out[] = { l, r };
    const bool canIdle = ! transport.isPlaying() && ! liveCame && ! feeding && ! previewWant.load() && ! previewOn.load() && voices->quiet();
    if (canIdle && silentQuanta >= static_cast<int> (3.0 * sr / dsp::quantum))
    {
        mixer->skip (dsp::quantum); // silence: the tails died away seconds ago
        idle = true;
    }
    else
    {
        voices->renderQuantum (out, 0, dsp::quantum);
        idle = false;
        float pk = 0;
        for (int i = 0; i < dsp::quantum; ++i)
            pk = std::max (pk, std::max (std::abs (l[i]), std::abs (r[i])));
        silentQuanta = canIdle && pk < 1e-5f ? silentQuanta + 1 : 0;
    }
    {
        // where the dip is as heard now (the render runs ahead of what is heard)
        const double heard = std::max (0.0, now - (renderedTime.load() - heardTime.load()));
        double ph = 0, lv = 0;
        bool valid = false;
        if (previewOn.load())
            valid = preview.current (heard, ph, lv);
        else if (transport.isPlaying())
            valid = mixer->ascNowAt (heard, ph, lv);
        ascPhase = static_cast<float> (ph);
        ascLvl = static_cast<float> (lv);
        ascValid = valid;
        ascStep = previewOn.load() ? preview.stepAt (heard) : -1;
    }
    {
        // the meters and the tap (the UI reads them under the lock)
        const juce::SpinLock::ScopedLockType sl (meterLock);
        float ml = 0, mr = 0;
        for (int i = 0; i < dsp::quantum; ++i)
        {
            ml = std::max (ml, std::abs (l[i]));
            mr = std::max (mr, std::abs (r[i]));
        }
        auto& mm = meters["master"];
        mm = { std::max (mm.first, ml), std::max (mm.second, mr) };
        const float* tapSrc = nullptr;
        float mid[dsp::quantum];
        if (tapId == "master")
        {
            for (int i = 0; i < dsp::quantum; ++i)
                mid[i] = .5f * (l[i] + r[i]);
            tapSrc = mid;
        }
        mixer->forEachStrip ([&] (const juce::String& id, Strip& s)
        {
            auto& m = meters[id];
            m = { std::max (m.first, s.peakL), std::max (m.second, s.peakR) };
            s.peakL = s.peakR = 0;
            if (id == tapId)
                tapSrc = s.lastOut;
        });
        if (tapSrc != nullptr)
            for (int i = 0; i < dsp::quantum; ++i)
            {
                tap[tapPos] = tapSrc[i];
                tapPos = (tapPos + 1) % tap.size();
            }
    }

    int start1, size1, start2, size2;
    fifo.prepareToWrite (dsp::quantum, start1, size1, start2, size2);
    for (int i = 0; i < size1; ++i)
    {
        ringL[static_cast<size_t> (start1 + i)] = l[i];
        ringR[static_cast<size_t> (start1 + i)] = r[i];
    }
    for (int i = 0; i < size2; ++i)
    {
        ringL[static_cast<size_t> (start2 + i)] = l[size1 + i];
        ringR[static_cast<size_t> (start2 + i)] = r[size1 + i];
    }
    fifo.finishedWrite (size1 + size2);

    renderedTime = mixer->time();
    if (transport.isPlaying() && ! transport.isHeld())
        stepAtRendered = transport.position() - (transport.nextStepTime() - mixer->time()) / stepSeconds.load();
}

std::pair<float, float> LivePlayer::takeMeter (const juce::String& id)
{
    const juce::SpinLock::ScopedLockType sl (meterLock);
    // (a channel with a mix of its own in some patterns: the loudest of its strips)
    std::pair<float, float> v;
    for (auto& [strip, m] : meters)
        if (strip == id || (strip.length() > id.length() && strip.startsWith (id) && strip[id.length()] == '@'))
        {
            v = { std::max (v.first, m.first), std::max (v.second, m.second) };
            m = {};
        }
    return v;
}

void LivePlayer::setTap (const juce::String& id)
{
    const juce::SpinLock::ScopedLockType sl (meterLock);
    if (tapId != id)
    {
        tapId = id;
        std::fill (tap.begin(), tap.end(), 0.0f);
    }
}

int LivePlayer::readTap (float* dest, int n)
{
    const juce::SpinLock::ScopedLockType sl (meterLock);
    n = std::min (n, static_cast<int> (tap.size()));
    for (int i = 0; i < n; ++i)
        dest[i] = tap[(tapPos + tap.size() - static_cast<size_t> (n) + static_cast<size_t> (i)) % tap.size()];
    return n;
}
} // namespace bb::engine
