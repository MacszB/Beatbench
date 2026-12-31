#include "engine/AudioEngine.h"

#include "engine/LivePlayer.h"

#include <algorithm>
#include <cmath>

namespace bb
{
void AudioEngine::prepare (double newSampleRate) noexcept
{
    sampleRate.store (newSampleRate);
    tone.prepare (newSampleRate);
}

void AudioEngine::renderBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            std::fill (outputs[ch], outputs[ch] + numSamples, 0.0f);

    const bool playTone = toneEnabled.load (std::memory_order_relaxed);
    if (playTone && ! toneWasEnabled)
        tone.reset(); // start each tone at phase 0, so it starts without a click
    toneWasEnabled = playTone;

    if (playTone)
        tone.addTo (outputs, numOutputs, numSamples);

    if (auto* player = live.load (std::memory_order_acquire))
    {
        player->read (outputs, numOutputs, numSamples);
        player->wake(); // it tops the buffer up now rather than at its next look
    }

    // the one-shot clip (a new one starts from its beginning)
    if (const auto* next = nextClip.load (std::memory_order_acquire); next != clip)
    {
        // the one before it fades out over the same 10 ms, so taking over never clicks
        const bool sounding = clip != nullptr && ! clipOver && clipPos < clip->left.size();
        tail = sounding && fadeLeft < 0 && next != nullptr ? clip : nullptr;
        tailPos = clipPos;
        tailLeft = fadeLength;
        const bool stays = sounding && next != nullptr && next->keepsPlace && next->loops && clip->loops && next->left.size() == clip->left.size();
        clip = next;
        clipPos = stays ? clipPos : next != nullptr && next->startAt < next->left.size() ? next->startAt : 0;
        clipGiven = 0;
        clipOver = false;
        fadeLeft = -1;
    }
    if (tail != nullptr)
    {
        const size_t n = std::min ({ static_cast<size_t> (numSamples), static_cast<size_t> (tailLeft), std::min (tail->left.size(), tail->ready.load (std::memory_order_acquire)) - tailPos });
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
            {
                const auto& src = ch == 0 ? tail->left : tail->right;
                for (size_t i = 0; i < n; ++i)
                    outputs[ch][i] += src[tailPos + i] * static_cast<float> (tailLeft - static_cast<int> (i)) / fadeLength;
            }
        tailPos += n;
        tailLeft -= static_cast<int> (n);
        if (n == 0 || tailLeft <= 0)
            tail = nullptr;
    }
    if (clip != nullptr && fadeLeft < 0 && fadeTarget.load (std::memory_order_acquire) == clip)
        fadeLeft = fadeLength;
    if (clip != nullptr && clip->loops)
    {
        const size_t size = clip->left.size();
        if (size > 0 && ! clipOver)
            for (int i = 0; i < numSamples; ++i)
            {
                float v = clip->joins && clipGiven < fadeLength ? static_cast<float> (clipGiven) / fadeLength : 1.0f;
                if (fadeLeft >= 0)
                    v *= static_cast<float> (fadeLeft--) / fadeLength;
                for (int ch = 0; ch < numOutputs; ++ch)
                    if (outputs[ch] != nullptr)
                        outputs[ch][i] += (ch == 0 ? clip->left : clip->right)[clipPos] * v;
                ++clipGiven;
                if (++clipPos >= size)
                    clipPos = clip->loopFrom < size ? clip->loopFrom : 0;
                if (fadeLeft == 0)
                {
                    clipOver = true;
                    break;
                }
            }
        clipPlayedShared.store (clipPos, std::memory_order_relaxed);
        clipPlaying.store (size > 0 && ! clipOver, std::memory_order_relaxed);
    }
    else if (clip != nullptr)
    {
        const size_t avail = std::min (clip->left.size(), clip->ready.load (std::memory_order_acquire));
        size_t n = std::min (static_cast<size_t> (numSamples), avail - std::min (clipPos, avail));
        if (fadeLeft >= 0)
            n = std::min (n, static_cast<size_t> (fadeLeft));
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
            {
                const auto& src = ch == 0 ? clip->left : clip->right;
                for (size_t i = 0; i < n; ++i)
                    outputs[ch][i] += src[clipPos + i] * (clip->joins && clipPos + i < fadeLength ? static_cast<float> (clipPos + i) / fadeLength : 1.0f)
                                      * (fadeLeft >= 0 ? static_cast<float> (fadeLeft - static_cast<int> (i)) / fadeLength : 1.0f);
            }
        clipPos += n;
        if (fadeLeft >= 0)
        {
            fadeLeft -= static_cast<int> (n);
            if (fadeLeft <= 0)
                clipPos = clip->left.size(); // faded out: done
        }
        clipPlayedShared.store (clipPos, std::memory_order_relaxed);
        clipPlaying.store (clipPos < clip->left.size(), std::memory_order_relaxed);
    }
    else
    {
        clipPlaying.store (false, std::memory_order_relaxed);
    }

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            for (int i = 0; i < numSamples; ++i)
                peak = std::max (peak, std::abs (outputs[ch][i]));

    outputPeak.store (peak, std::memory_order_relaxed);
    clipInUse.store (clip, std::memory_order_relaxed);
    tailInUse.store (tail, std::memory_order_relaxed);
    blocksDone.fetch_add (1, std::memory_order_release);
}

void AudioEngine::playClip (std::shared_ptr<const Clip> newClip)
{
    fadeTarget.store (nullptr, std::memory_order_release); // (a new clip: no old fade applies to it)
    nextClip.store (newClip.get(), std::memory_order_release);
    lastStarted = newClip.get();
    if (newClip != nullptr)
        clipPlaying.store (true);
    const auto now = blocksDone.load (std::memory_order_acquire);
    if (! keepAlive.empty())
        keepAlive.back().replacedAt = now;
    keepAlive.push_back ({ std::move (newClip), 0 });
    // two blocks have ended since it was replaced: the second one began after that, so it saw the new clip
    // (with no device running no block ends: they are kept, up to a limit)
    const auto* inUse = clipInUse.load();
    const auto* fading = tailInUse.load();
    while (keepAlive.size() > 1)
    {
        const auto& old = keepAlive.front();
        const bool done = now >= old.replacedAt + 2 && old.clip.get() != inUse && old.clip.get() != fading;
        if (! done && keepAlive.size() < 200)
            break;
        keepAlive.pop_front();
    }
}

void AudioEngine::startRecording()
{
    if (recRing.empty())
    {
        recRing.assign (48000 * 20 * 2, 0.0f); // 20 s of slack between the callback and the message thread
        recFifo.setTotalSize (48000 * 20);
    }
    recFifo.reset();
    recInputs = 0;
    recording = true;
}

void AudioEngine::takeRecorded (std::vector<float>& in1, std::vector<float>& in2)
{
    int s1, n1, s2, n2;
    recFifo.prepareToRead (recFifo.getNumReady(), s1, n1, s2, n2);
    const bool two = recInputs.load() > 1;
    for (auto [s, n] : { std::pair { s1, n1 }, std::pair { s2, n2 } })
        for (int i = 0; i < n; ++i)
        {
            in1.push_back (recRing[static_cast<size_t> (2 * (s + i))]);
            if (two)
                in2.push_back (recRing[static_cast<size_t> (2 * (s + i) + 1)]);
        }
    recFifo.finishedRead (n1 + n2);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs,
                                                    float* const* outputChannelData,
                                                    int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    const juce::ScopedNoDenormals noDenormals; // (see LivePlayer::run)
    renderBlock (outputChannelData, numOutputChannels, numSamples);
    const bool mon = monitor.load (std::memory_order_relaxed) && recording.load (std::memory_order_relaxed);
    if (! externalInput.load (std::memory_order_acquire))
    {
        pushInput (inputs, numInputs, numSamples);
        // monitoring: the stronger input (a silent one, or the second mic of a laptop's array, isn't mixed in)
        if (mon && numInputs > 0)
        {
            const float* src = inputs[monSide.load (std::memory_order_relaxed) == 1 && numInputs > 1 && inputs[1] != nullptr ? 1 : 0];
            if (src != nullptr)
                addMonitor (outputChannelData, numOutputChannels, src, numSamples);
        }
        return;
    }
    // a microphone on another device: what it sent since the last block, kept to a couple of blocks so
    // the delay stays short (the two clocks drift apart slowly)
    const int ready = monFifo.getNumReady();
    if (ready > 3 * numSamples + 512)
    {
        int s1, n1, s2, n2;
        monFifo.prepareToRead (ready - numSamples, s1, n1, s2, n2);
        monFifo.finishedRead (n1 + n2);
    }
    int s1, n1, s2, n2;
    monFifo.prepareToRead (numSamples, s1, n1, s2, n2);
    if (mon && externalSameRate.load (std::memory_order_relaxed) && static_cast<size_t> (n1 + n2) <= monBuf.size())
    {
        for (int i = 0; i < n1; ++i)
            monBuf[static_cast<size_t> (i)] = monRing[static_cast<size_t> (s1 + i)];
        for (int i = 0; i < n2; ++i)
            monBuf[static_cast<size_t> (n1 + i)] = monRing[static_cast<size_t> (s2 + i)];
        addMonitor (outputChannelData, numOutputChannels, monBuf.data(), n1 + n2);
    }
    monFifo.finishedRead (n1 + n2);
}

AudioEngine::MonitorFx::MonitorFx (double sr, const juce::var& fx, double volume, double pan) : chain (sr, 0.0)
{
    chain.set (fx, 0.0, false);
    // the strip's volume (vol squared) and an equal-power pan
    const double g = volume * volume, a = (std::clamp (pan, -1.0, 1.0) + 1) * juce::MathConstants<double>::pi / 4;
    gainL = static_cast<float> (g * std::cos (a) * std::sqrt (2.0));
    gainR = static_cast<float> (g * std::sin (a) * std::sqrt (2.0));
}

void AudioEngine::setMonitorFx (std::shared_ptr<MonitorFx> fx)
{
    monFx.store (fx.get(), std::memory_order_release);
    monFxAlive.push_back (std::move (fx));
    while (monFxAlive.size() > 4) // the audio thread moves on within one block
        monFxAlive.pop_front();
}

void AudioEngine::addMonitor (float* const* out, int numOut, const float* mono, int n) noexcept
{
    auto* fx = monFx.load (std::memory_order_acquire);
    if (fx == nullptr)
    {
        for (int c = 0; c < std::min (2, numOut); ++c)
            if (out[c] != nullptr)
                for (int i = 0; i < n; ++i)
                    out[c][i] += mono[i];
        return;
    }
    // through the track's voice effects, 128 samples at a time
    for (int off = 0; off < n; off += 128)
    {
        const int k = std::min (128, n - off);
        float l[128] {}, r[128] {};
        fx->chain.process (mono + off, l, r, k);
        if (numOut > 0 && out[0] != nullptr)
            for (int i = 0; i < k; ++i)
                out[0][off + i] += l[i] * fx->gainL;
        if (numOut > 1 && out[1] != nullptr)
            for (int i = 0; i < k; ++i)
                out[1][off + i] += r[i] * fx->gainR;
    }
}

void AudioEngine::pushInput (const float* const* inputs, int numInputs, int numSamples) noexcept
{
    // the input: its level, and the recording
    float pk = 0;
    inputCount.store (numInputs, std::memory_order_relaxed);
    for (int c = 0; c < numInputs; ++c)
        if (inputs[c] != nullptr)
        {
            float cp = 0;
            for (int i = 0; i < numSamples; ++i)
                cp = std::max (cp, std::abs (inputs[c][i]));
            pk = std::max (pk, cp);
            if (c < 8)
                chanPeak[static_cast<size_t> (c)].store (std::max (chanPeak[static_cast<size_t> (c)].load (std::memory_order_relaxed), cp), std::memory_order_relaxed);
        }
    inputPeak.store (std::max (inputPeak.load (std::memory_order_relaxed), pk), std::memory_order_relaxed);
    if (numInputs <= 0)
        return;
    const float* a = inputs[0];
    const float* b = numInputs > 1 && inputs[1] != nullptr ? inputs[1] : nullptr;
    feed.write (a, b, numSamples); // an armed audio track hears its input through its strip
    {
        // which input is stronger, over about half a second (for monitoring)
        double e[2] = { 0, 0 };
        for (int i = 0; i < numSamples; ++i)
        {
            e[0] += a != nullptr ? static_cast<double> (a[i]) * a[i] : 0.0;
            e[1] += b != nullptr ? static_cast<double> (b[i]) * b[i] : 0.0;
        }
        for (int c = 0; c < 2; ++c)
            monEnergy[c] = monEnergy[c] * .97 + e[c];
        monSide.store (monEnergy[1] > monEnergy[0] * 1.2 ? 1 : monEnergy[0] > monEnergy[1] * 1.2 ? 0 : monSide.load (std::memory_order_relaxed), std::memory_order_relaxed);
    }
    if (externalInput.load (std::memory_order_relaxed))
    {
        // for monitoring on the playback device: the stronger input
        const float* src = monSide.load (std::memory_order_relaxed) == 1 && b != nullptr ? b : a;
        int s1, n1, s2, n2;
        monFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i)
            monRing[static_cast<size_t> (s1 + i)] = src != nullptr ? src[i] : 0.0f;
        for (int i = 0; i < n2; ++i)
            monRing[static_cast<size_t> (s2 + i)] = src != nullptr ? src[n1 + i] : 0.0f;
        monFifo.finishedWrite (n1 + n2);
    }
    if (recording.load (std::memory_order_acquire) && ! recRing.empty())
    {
        int s1, n1, s2, n2;
        recFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
        recInputs.store (b != nullptr ? 2 : 1, std::memory_order_relaxed);
        const auto put = [&] (int at, int i)
        {
            recRing[static_cast<size_t> (2 * at)] = a != nullptr ? a[i] : 0.0f;
            recRing[static_cast<size_t> (2 * at + 1)] = b != nullptr ? b[i] : 0.0f;
        };
        for (int i = 0; i < n1; ++i)
            put (s1 + i, i);
        for (int i = 0; i < n2; ++i)
            put (s2 + i, n1 + i);
        recFifo.finishedWrite (n1 + n2);
    }
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device != nullptr ? device->getCurrentSampleRate() : 48000.0);
    if (auto* player = live.load())
        player->prepare (getSampleRate()); // starts its render-ahead thread at this rate
    deviceRunning.store (true);
}

void AudioEngine::audioDeviceStopped()
{
    deviceRunning.store (false);
    outputPeak.store (0.0f);
}
std::vector<float> pickInput (const std::vector<float>& a, const std::vector<float>& b, int& chosen)
{
    if (b.size() != a.size() || b.empty())
    {
        chosen = 1;
        return a;
    }
    double ea = 0, eb = 0, eab = 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        ea += static_cast<double> (a[i]) * a[i];
        eb += static_cast<double> (b[i]) * b[i];
        eab += static_cast<double> (a[i]) * b[i];
    }
    if (eb < ea / 16 || (ea >= eb && eab / std::sqrt (std::max (1e-20, ea * eb)) <= .95))
    {
        chosen = 1;
        return a;
    }
    if (ea < eb / 16 || eab / std::sqrt (std::max (1e-20, ea * eb)) <= .95)
    {
        chosen = 2;
        return b;
    }
    chosen = 0;
    std::vector<float> m (a.size());
    for (size_t i = 0; i < a.size(); ++i)
        m[i] = .5f * (a[i] + b[i]);
    return m;
}

} // namespace bb
