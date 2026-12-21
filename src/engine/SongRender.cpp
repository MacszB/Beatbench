#include "engine/SongRender.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <algorithm>
#include <cmath>

namespace bb::engine
{
VoiceMixer::VoiceMixer (Mixer& m, VoiceContext& context, const model::SoundCatalog& catalog)
    : mixer (m), cx (context), sounds (catalog)
{
}

void VoiceMixer::trigger (const NoteTrigger& note)
{
    pending.push_back (note);
    sorted = false;
}

void VoiceMixer::buildVoices (int n)
{
    if (! sorted)
    {
        // stable: notes at the same time keep the order they were scheduled in
        std::stable_sort (pending.begin() + static_cast<std::ptrdiff_t> (next), pending.end(),
                          [] (const NoteTrigger& a, const NoteTrigger& b) { return a.time < b.time; });
        sorted = true;
    }

    // Build the voices that start before this quantum ends.
    const double now = mixer.time();
    const double end = now + n / mixer.sampleRate();
    while (next < pending.size() && pending[next].time < end)
    {
        const auto& note = pending[next++];
        const auto ch = model::chan (S, note.channelId);
        if (! js::truthy (ch))
            continue;
        if (js::get (ch, "type").toString() == "sampler")
        {
            auto sn = sampler::makeNote (ch, note.time, note.pitch, note.duration, note.velocity, note.bend, note.tone, now, cx.sampleRate, cx.bpm);
            if (! sn)
                continue;
            // "cut itself": a new note silences the one before it
            if (sn->cut)
                for (auto& s : samplers)
                    if (s.channelId == note.channelId && s.note.t < note.time - 1e-4 && s.note.end > note.time)
                        sampler::cutNote (s.note, note.time, false);
            samplers.push_back ({ note.channelId, std::move (*sn), &mixer.strip (note.channelId) });
            ++played;
            continue;
        }
        if (auto voice = makeVoice (ch, note, now, cx, sounds))
        {
            active.push_back ({ std::move (voice), &mixer.strip (note.channelId) });
            ++played;
        }
    }

}

void VoiceMixer::playQuantum (float* const* out, int offset, int n) noexcept
{
    // Play the voices into their strips (mono voices feed both sides), then mix.
    float mono[dsp::quantum];
    for (auto& a : active)
    {
        std::fill (mono, mono + n, 0.0f);
        a.voice->process (mono, n);
        for (int i = 0; i < n; ++i)
        {
            a.strip->input.l[i] += mono[i];
            a.strip->input.r[i] += mono[i];
        }
    }
    // sampler notes: one graph feeds both sides, or two feed one side each
    for (auto& s : samplers)
    {
        const bool stereo = s.note.graphs.size() > 1;
        for (size_t g = 0; g < s.note.graphs.size(); ++g)
        {
            std::fill (mono, mono + n, 0.0f);
            s.note.graphs[g]->process (mono, n);
            for (int i = 0; i < n; ++i)
            {
                if (! stereo || g == 0)
                    s.strip->input.l[i] += mono[i];
                if (! stereo || g == 1)
                    s.strip->input.r[i] += mono[i];
            }
        }
    }
    float* o[] = { out[0] + offset, out[1] + offset };
    mixer.process (o, n);

    // Voices whose sources have all stopped are done. (Freeing them here is fine offline; the
    // live engine hands them back to the message thread instead.)
    const double after = mixer.time();
    active.erase (std::remove_if (active.begin(), active.end(), [after] (const Active& a) { return a.voice->endTime() < after; }), active.end());
    samplers.erase (std::remove_if (samplers.begin(), samplers.end(), [after] (const SamplerActive& s) { return s.note.graphs.empty() || s.note.graphs[0]->endTime() < after; }),
                    samplers.end());
}

void VoiceMixer::stopSamplers (double at)
{
    for (auto& s : samplers)
        if (s.note.end > at)
            sampler::cutNote (s.note, at, true);
}

SongRenderResult renderSong (const juce::var& S, const SongRenderOptions& o, const model::SoundCatalog& sounds)
{
    SongRenderResult r;
    const double sr = o.sampleRate, sd = model::stepSec (S);

    // One random stream in the web app's order: the reverb impulse (build), the noise buffer,
    // then each noise voice's start offset.
    VoiceContext cx;
    cx.sampleRate = sr;
    cx.bpm = model::stepSec (S) > 0 ? 15 / model::stepSec (S) : 120;
    cx.random = dsp::JsRandom (o.seed);
    Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    mixer.bypassDynamics = o.bypassDynamics;
    cx.noise = VoiceContext::makeNoise (sr, cx.random);

    Scheduler scheduler (sounds);
    scheduler.setProject (S);
    const auto range = scheduler.renderRange (o.what, o.repeats);
    constexpr double lead = .02;
    r.seconds = lead + (range.b - range.a) * sd + (o.tail ? 3 : .4);
    const auto length = static_cast<size_t> (std::ceil (r.seconds * sr));

    // audio.js: syncE(true), then every strip's dk gain = base
    mixer.sync (S, 0, true);
    if (const auto* channels = js::get (S, "channels").getArray())
        for (auto& c : *channels)
            if (auto* s = mixer.findStrip (js::get (c, "id").toString()))
                s->dk.setValue (static_cast<float> (s->base()));

    VoiceMixer voices (mixer, cx, sounds);
    voices.setProject (S);
    scheduler.scheduleRender (o.what, o.repeats, voices, lead);

    r.left.assign (length, 0.0f);
    r.right.assign (length, 0.0f);
    float* out[] = { r.left.data(), r.right.data() };
    size_t lastReport = 0;
    for (size_t offset = 0; offset < length; offset += dsp::quantum)
    {
        voices.renderQuantum (out, static_cast<int> (offset), static_cast<int> (std::min<size_t> (dsp::quantum, length - offset)));
        if (o.onProgress && offset - lastReport > length / 50)
        {
            lastReport = offset;
            o.onProgress (static_cast<double> (offset) / static_cast<double> (length));
        }
    }
    if (o.onProgress)
        o.onProgress (1.0);
    r.voicesPlayed = voices.voicesPlayed();
    return r;
}

double exportGain (const std::vector<float>& left, const std::vector<float>& right)
{
    float peak = 0;
    for (auto v : left)
        peak = std::max (peak, std::abs (v));
    for (auto v : right)
        peak = std::max (peak, std::abs (v));
    return peak > .977f ? .977 / peak : 1.0;
}
} // namespace bb::engine
