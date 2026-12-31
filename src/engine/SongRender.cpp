#include "engine/SongRender.h"
#include "model/PatternMix.h"
#include "engine/Profile.h"

#include <optional>
#include "vocals/VocalProcessor.h"

#include "model/JsValue.h"
#include "model/Portamento.h"
#include "model/Project.h"

#include <algorithm>
#include <cmath>

namespace bb::engine
{
namespace
{
// how long a held note takes to fade once it is let go
double releaseOf (const juce::var& ch) { return .04 + .25 * (.5 + 1.5 * (js::isNullish (js::get (ch, "rel")) ? 1.0 / 3 : js::toNumber (ch, "rel"))); }
} // namespace

VoiceMixer::VoiceMixer (Mixer& m, VoiceContext& context, const model::SoundCatalog& catalog)
    : mixer (m), cx (context), sounds (catalog)
{
}

void VoiceMixer::trigger (const NoteTrigger& note)
{
    pending.push_back (note);
    sorted = false;
}

// ---------------------------------------------------------------------------
double VoiceMixer::Slide::at (double t) noexcept
{
    const auto now = [this] (const Leg& l, double when) { return p0 + (l.pitch - p0) * std::clamp (l.len > 0 ? (when - l.t) / l.len : 1.0, 0.0, 1.0); };
    while (leg + 1 < legs.size() && legs[leg + 1].t <= t)
    {
        p0 = now (legs[leg], legs[leg + 1].t);
        ++leg;
    }
    return leg < legs.size() && t >= legs[leg].t ? now (legs[leg], t) : p0;
}

void VoiceMixer::Slide::go (double t, double len, double pitch)
{
    // what was planned after t is off
    p0 = at (t);
    legs.assign (1, { t, len, pitch });
    leg = 0;
}

bool VoiceMixer::sounding (const std::shared_ptr<Slide>& s) const
{
    const double now = mixer.time();
    return s != nullptr
           && (std::any_of (active.begin(), active.end(), [&] (const Active& a) { return a.slide == s && a.voice->endTime() > now; })
               || std::any_of (samplers.begin(), samplers.end(), [&] (const SamplerActive& a) { return a.slide == s && a.note.end > now; }));
}

void VoiceMixer::cutSlide (const std::shared_ptr<Slide>& s, double at)
{
    if (s == nullptr)
        return;
    for (auto& a : active)
        if (a.slide == s && a.releaseAt > at)
        {
            a.releaseAt = at;
            a.releaseLen = .012;
            a.voice->endAt (at + .02);
            a.liveKey = 0;
        }
    for (auto& a : samplers)
        if (a.slide == s && a.note.end > at)
        {
            sampler::cutNote (a.note, at, true);
            a.liveKey = 0;
        }
}

std::shared_ptr<VoiceMixer::Slide> VoiceMixer::startSlide (Mono& m, double t, double pitch, double seconds, bool connected, bool always)
{
    const double from = m.slide != nullptr && (connected || always) ? m.slide->at (t) : pitch;
    cutSlide (m.slide, t);
    m.slide = std::make_shared<Slide>();
    m.slide->base = pitch;
    m.slide->p0 = from;
    m.slide->go (t, seconds, pitch);
    return m.slide;
}

bool VoiceMixer::carryOn (const NoteTrigger& note)
{
    const auto it = monos.find (note.channelId);
    if (it == monos.end() || ! note.glide || ! note.glide->legato)
        return false;
    auto& m = it->second;
    const auto& g = *note.glide;
    const double end = note.time + g.hold;
    // (a voice that was built before the notes were edited may be too short: then a new one takes over)
    if (note.time > m.gateEnd + .03 || m.voiceEnd < end - .01 || ! sounding (m.slide))
        return false;
    m.slide->go (note.time, g.seconds, *note.pitch);
    m.gateEnd = end + g.slack;
    if (note.bend != 0) // the note's own bend follows once it has arrived
        m.slide->legs.push_back ({ note.time + g.seconds, std::max (.01, note.duration - g.seconds), *note.pitch + note.bend });
    for (auto& [when, pitch, seconds] : g.returns)
        if (m.slide->legs.back().t < note.time + when)
            m.slide->legs.push_back ({ note.time + when, seconds, pitch });
    // the last note ends the sound, if the voice was built to last longer
    for (auto& a : active)
        if (a.slide == m.slide)
        {
            const bool early = g.last && m.voiceEnd > end + .01;
            a.releaseAt = early ? end : 1e300;
            if (early)
                a.voice->endAt (std::min (a.voice->endTime() - .05, end + a.releaseLen + .02));
        }
    for (auto& a : samplers)
        if (a.slide == m.slide && g.last && m.voiceEnd > end + .01)
            sampler::cutNote (a.note, end, true);
    return true;
}

void VoiceMixer::stopGlides (double at)
{
    for (auto& [id, m] : monos)
        if (m.keys.empty())
        {
            for (auto& a : active)
                if (a.slide != nullptr && a.slide == m.slide && a.releaseAt > at)
                {
                    a.releaseAt = at;
                    a.voice->endAt (std::min (a.voice->endTime() - .05, at + a.releaseLen + .02));
                }
            m.gateEnd = m.voiceEnd = -1e9;
        }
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
        auto note = pending[next++];
        const auto ch = model::chan (S, note.channelId);
        if (! js::truthy (ch))
            continue;
        std::shared_ptr<Slide> slide;
        if (note.glide && note.pitch)
        {
            if (carryOn (note))
            {
                ++played;
                continue;
            }
            const auto& g = *note.glide;
            auto& m = monos[note.channelId];
            slide = startSlide (m, note.time, *note.pitch, g.seconds, note.time <= m.gateEnd + .03, g.always);
            const bool more = g.legato && ! g.last;
            if (g.legato || ! g.returns.empty())
            {
                if (note.bend != 0 && (more || ! g.returns.empty()))
                {
                    slide->legs.push_back ({ note.time + g.seconds, std::max (.01, note.duration - g.seconds), *note.pitch + note.bend });
                    note.bend = 0;
                }
                for (auto& [when, pitch, seconds] : g.returns)
                    if (slide->legs.back().t < note.time + when)
                        slide->legs.push_back ({ note.time + when, seconds, pitch });
                note.duration = g.legato ? g.hold + g.slack : g.own;
            }
            m.voiceEnd = note.time + note.duration;
            m.gateEnd = g.legato ? m.voiceEnd : note.time + g.own;
        }
        if (js::get (ch, "type").toString() == "vst3")
        {
            if (auto* pv = pluginOf (note.channelId))
            {
                pv->note (note.time, note.pitch ? juce::roundToInt (*note.pitch) : 60, note.duration, note.velocity, note.bend);
                ++played;
            }
            continue;
        }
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
            samplers.push_back ({ note.channelId, std::move (*sn), mixer.hold (note.channelId) });
            if (slide != nullptr)
                for (auto& g : samplers.back().note.graphs)
                    g->startBend ((slide->p0 - slide->base) * 100);
            samplers.back().slide = std::move (slide);
            ++played;
            continue;
        }
        if (auto voice = makeVoice (ch, note, now, cx, sounds))
        {
            active.push_back ({ std::move (voice), mixer.hold (note.channelId) });
            if (slide != nullptr)
            {
                active.back().voice->startBend ((slide->p0 - slide->base) * 100);
                active.back().releaseLen = releaseOf (ch);
                active.back().slide = std::move (slide);
            }
            ++played;
        }
    }

}

std::vector<float> metronomeClick (double sr, int kind, bool accent, float volume)
{
    // audio.js click: a click (sine), a woodblock (band-passed noise) or a beep (square), 70 ms;
    // peak .3 (accent) or .18, scaled by the volume setting (.7 is the default)
    const double peak = (accent ? .3 : .18) * volume / .7;
    std::vector<float> out (static_cast<size_t> (.07 * sr), 0.0f);
    if (peak <= 0)
        return out;
    const double f = kind == 2 ? (accent ? 1000.0 : 800.0) : accent ? 1760.0 : 1320.0;
    const auto bp = dsp::Biquad::coefficients (dsp::Biquad::Type::bandpass, sr, accent ? 2100.0 : 1500.0, 9.0, 0.0, 0.0);
    double phase = 0, z1 = 0, z2 = 0;
    juce::uint32 seed = accent ? 12345u : 54321u;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double u = static_cast<double> (i) / sr;
        double g, v;
        if (kind == 0)
            g = u < .001 ? peak * u / .001 : peak * std::pow (.0008 / peak, (u - .001) / .049);
        else if (kind == 1)
            g = u < .001 ? peak * 3.2 * u / .001 : peak * 3.2 * std::pow (.0008 / (peak * 3.2), std::min (1.0, (u - .001) / .034));
        else
            g = u < .001 ? peak * .45 * u / .001 : u < .045 ? peak * .45 : u < .06 ? peak * .45 * (.06 - u) / .015 : 0.0;
        if (kind == 1)
        {
            seed = seed * 1664525u + 1013904223u;
            const double x = static_cast<double> (seed >> 8) / 8388608.0 - 1.0;
            v = bp.b0 * x + z1;
            z1 = bp.b1 * x - bp.a1 * v + z2;
            z2 = bp.b2 * x - bp.a2 * v;
        }
        else if (kind == 2)
        {
            // band-limited: the odd harmonics below Nyquist
            v = 0;
            for (int k = 1; k * f < sr / 2; k += 2)
                v += std::sin (k * phase) / k;
            v *= 4 / juce::MathConstants<double>::pi;
        }
        else
            v = std::sin (phase);
        phase += 2 * juce::MathConstants<double>::pi * f / sr;
        out[i] = static_cast<float> (v * g);
    }
    return out;
}

void VoiceMixer::click (double t, bool accent)
{
    // made here (off the audio thread), played by playQuantum
    if (clickVolume.load() <= 0)
        return;
    clicks.push_back ({ t, metronomeClick (mixer.sampleRate(), clickKind.load(), accent, clickVolume.load()) });
}

void VoiceMixer::playQuantum (float* const* out, int offset, int n) noexcept
{
    // Play the voices into their strips (mono voices feed both sides), then mix.
    float mono[dsp::quantum];
    const double t0 = mixer.time(), dt = 1 / mixer.sampleRate();
    std::optional<prof::Scope> part;
    part.emplace (prof::voices);
    for (auto& a : active)
    {
        if (a.slide != nullptr)
            a.voice->setLiveBend ((a.slide->at (t0 + n * dt) - a.slide->base) * 100 + a.bend);
        std::fill (mono, mono + n, 0.0f);
        a.voice->process (mono, n);
        if (a.releaseAt < t0 + n * dt)
            for (int i = 0; i < n; ++i)
                mono[i] *= static_cast<float> (std::clamp (1 - (t0 + i * dt - a.releaseAt) / a.releaseLen, 0.0, 1.0)); // a live note let go
        for (int i = 0; i < n; ++i)
        {
            a.strip->input.l[i] += mono[i];
            a.strip->input.r[i] += mono[i];
        }
    }
    // plug-in parameters whose lane points are due in this quantum
    {
        const double end = t0 + n * dt;
        size_t k = 0;
        for (; k < paramChanges.size() && paramChanges[k].t < end; ++k)
            paramChanges[k].p->setValue (paramChanges[k].v);
        if (k > 0)
            paramChanges.erase (paramChanges.begin(), paramChanges.begin() + static_cast<std::ptrdiff_t> (k));
    }
    // VST3 instruments: each plays its MIDI for this quantum into its strip
    part.emplace (prof::plugins);
    if (plugins != nullptr)
        for (auto& [id, pv] : *plugins)
            if (auto* st = mixer.findStrip (id))
                pv->process (t0, mixer.sampleRate(), st->input.l, st->input.r, n, mixer.song);
    // sampler notes: one graph feeds both sides, or two feed one side each
    part.emplace (prof::samplers);
    for (auto& s : samplers)
    {
        const bool stereo = s.note.graphs.size() > 1;
        if (s.slide != nullptr)
            for (auto& g : s.note.graphs)
                g->setLiveBend ((s.slide->at (t0 + n * dt) - s.slide->base) * 100 + s.bend);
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
    // vocal takes: each into its track's chain (or straight into the strip if it has none)
    if (! clips.empty())
    {
        std::map<juce::String, std::array<float, dsp::quantum>> byChannel, sideOf;
        for (auto& c : clips)
        {
            auto& buf = byChannel.try_emplace (c.channelId).first->second;
            auto& side = sideOf.try_emplace (c.channelId).first->second;
            const auto& x = c.take->raw;
            const auto& xr = c.take->right; // harmonies: a right side too
            const double f = std::min (.004, c.dur / 3), end = std::min (c.when + c.dur, c.stopAt + .03);
            for (int i = 0; i < n; ++i)
            {
                const double t = t0 + i * dt;
                if (t < c.when || t >= end)
                    continue;
                const double pos = (c.off + (t - c.when)) * c.take->sampleRate;
                const auto k = static_cast<size_t> (pos);
                if (k + 1 >= x.size())
                    continue;
                const double fr = pos - static_cast<double> (k), v = x[k] * (1 - fr) + x[k + 1] * fr;
                double g = std::min (1.0, (t - c.when) / f) * std::min (1.0, (c.when + c.dur - t) / f);
                if (t > c.stopAt)
                    g *= std::exp (-(t - c.stopAt) / .004); // stopped: gone in a few ms
                g = std::max (0.0, g);
                if (k + 1 < xr.size())
                {
                    // stereo: the middle goes through the chain, the difference keeps the width
                    const double vr = xr[k] * (1 - fr) + xr[k + 1] * fr;
                    buf[static_cast<size_t> (i)] += static_cast<float> ((v + vr) * .5 * g);
                    side[static_cast<size_t> (i)] += static_cast<float> ((v - vr) * .5 * g);
                }
                else
                    buf[static_cast<size_t> (i)] += static_cast<float> (v * g);
            }
        }
        for (auto& [id, buf] : byChannel)
        {
            auto* const its = mixer.findStrip (id);
            if (its == nullptr)
                continue; // (its track was deleted)
            auto& strip = *its;
            const auto& side = sideOf[id];
            for (int i = 0; i < n; ++i)
            {
                strip.input.l[i] += side[static_cast<size_t> (i)];
                strip.input.r[i] -= side[static_cast<size_t> (i)];
            }
            if (auto* vc = mixer.vocalChain (id))
                vc->process (buf.data(), strip.input.l, strip.input.r, n);
            else
                for (int i = 0; i < n; ++i)
                {
                    strip.input.l[i] += buf[static_cast<size_t> (i)];
                    strip.input.r[i] += buf[static_cast<size_t> (i)];
                }
        }
        const double end = t0 + n * dt;
        clips.erase (std::remove_if (clips.begin(), clips.end(), [end] (const ClipSrc& c) { return c.when + c.dur < end || c.stopAt + .03 < end; }), clips.end());
    }
    // the metronome, into the master
    if (! clicks.empty())
    {
        auto* in = mixer.clickInput();
        const double sr = mixer.sampleRate();
        for (auto& c : clicks)
            for (int i = 0; i < n; ++i)
            {
                const auto k = static_cast<long long> (std::llround ((t0 + i * dt - c.t) * sr));
                if (k >= 0 && k < static_cast<long long> (c.samples.size()))
                    in[i] += c.samples[static_cast<size_t> (k)];
            }
        const double end = t0 + n * dt;
        clicks.erase (std::remove_if (clicks.begin(), clicks.end(), [end] (const Click& c) { return c.t + .07 < end; }), clicks.end());
    }
    float* o[] = { out[0] + offset, out[1] + offset };
    part.reset(); // (the mixer times its own parts)
    mixer.process (o, n);

    // Voices whose sources have all stopped are done. (Freeing them here is fine offline; the
    // live engine hands them back to the message thread instead.)
    const double after = mixer.time();
    active.erase (std::remove_if (active.begin(), active.end(), [after] (const Active& a) { return a.voice->endTime() < after; }), active.end());
    samplers.erase (std::remove_if (samplers.begin(), samplers.end(), [after] (const SamplerActive& s) { return s.note.graphs.empty() || s.note.graphs[0]->endTime() < after; }),
                    samplers.end());
}

void VoiceMixer::liveOn (const juce::var& ch, int note, double vel, juce::uint32 key, double now)
{
    const auto type = js::get (ch, "type").toString();
    const auto id = js::get (ch, "id").toString();
    if (type == "vocal" || id.isEmpty())
        return;
    if (type == "vst3")
    {
        if (auto* pv = pluginOf (id))
        {
            pv->liveNoteOn (now, note, vel, key);
            ++played;
        }
        return;
    }
    // Glide: the keys held on this channel share one voice; the latest one is heard
    const double glide = model::glideOf (ch, sounds);
    std::shared_ptr<Slide> slide;
    if (glide > 0)
    {
        auto& m = monos["live:" + id];
        const bool held = ! m.keys.empty();
        const bool carries = held && model::glideLegato (ch, sounds) && sounding (m.slide);
        m.keys.emplace_back (key, note);
        if (carries)
        {
            m.slide->go (now, glide, note);
            ++played;
            return;
        }
        slide = startSlide (m, now, note, glide, held, model::glideAlways (ch));
        m.voiceKey = key;
    }
    if (type == "sampler")
    {
        const auto smp = js::get (ch, "smp");
        const bool gated = js::truthy (js::get (js::get (smp, "env"), "on")) || js::truthy (js::get (smp, "loop"));
        sampler::NoteOptions o;
        o.hold = gated;
        auto sn = sampler::makeNote (ch, now, note, gated ? 30.0 : .3, vel, 0, std::nullopt, now, cx.sampleRate, cx.bpm, o);
        if (! sn)
            return;
        if (sn->cut)
            for (auto& s : samplers)
                if (s.channelId == id && s.note.t < now - 1e-4 && s.note.end > now)
                    sampler::cutNote (s.note, now, false);
        SamplerActive a { id, std::move (*sn), mixer.hold (id) };
        a.liveKey = key;
        a.bendKey = key;
        a.gated = gated;
        const auto env = js::get (smp, "env");
        a.rel = js::truthy (js::get (env, "on")) ? std::max (.004, js::toNumber (env, "r")) : .012;
        if (slide != nullptr)
            for (auto& g : a.note.graphs)
                g->startBend ((slide->p0 - slide->base) * 100);
        a.slide = std::move (slide);
        samplers.push_back (std::move (a));
        ++played;
        return;
    }
    // a synth note is held (30 s at most) until it is let go; a drum plays as a step
    const auto* s = sounds.find (type);
    const bool synth = s != nullptr && s->kind == "synth";
    NoteTrigger t;
    t.channelId = id;
    t.time = now;
    t.pitch = note;
    t.duration = synth ? 30.0 : .2;
    t.velocity = vel;
    t.step = false;
    if (auto voice = makeVoice (ch, t, now, cx, sounds))
    {
        Active a { std::move (voice), mixer.hold (id) };
        a.liveKey = synth ? key : 0; // a drum rings out whatever the key does
        a.bendKey = a.liveKey;
        a.releaseLen = releaseOf (ch);
        if (slide != nullptr)
            a.voice->startBend ((slide->p0 - slide->base) * 100);
        a.slide = std::move (slide);
        active.push_back (std::move (a));
        ++played;
    }
}

void VoiceMixer::liveBend (juce::uint32 key, double cents)
{
    if (key == 0)
        return;
    for (auto& [id, m] : monos) // a voice several keys share: the latest key bends it
        if (! m.keys.empty() && m.keys.back().first == key)
            key = m.voiceKey;
    if (plugins != nullptr)
        for (auto& [id, pv] : *plugins)
            if (pv->holds (key))
                pv->liveBend (mixer.time(), cents);
    for (auto& a : active)
        if (a.bendKey == key)
        {
            a.bend = cents;
            if (a.slide == nullptr)
                a.voice->setLiveBend (cents);
        }
    for (auto& s : samplers)
        if (s.bendKey == key)
        {
            s.bend = cents;
            if (s.slide == nullptr)
                for (auto& g : s.note.graphs)
                    g->setLiveBend (cents);
        }
}

void VoiceMixer::liveOff (juce::uint32 key, double at)
{
    if (key == 0)
        return;
    for (auto& [id, m] : monos)
    {
        const auto it = std::find_if (m.keys.begin(), m.keys.end(), [key] (auto& k) { return k.first == key; });
        if (it == m.keys.end())
            continue;
        const bool heard = it + 1 == m.keys.end();
        m.keys.erase (it);
        if (m.keys.empty())
        {
            key = m.voiceKey; // the last one let go ends the voice
            break;
        }
        // back to the key still held
        const auto ch = model::chan (S, id.fromFirstOccurrenceOf ("live:", false, false));
        if (heard && sounding (m.slide))
            m.slide->go (at, model::glideOf (ch, sounds), m.keys.back().second);
        return;
    }
    if (plugins != nullptr)
        for (auto& [id, pv] : *plugins)
            pv->liveNoteOff (at, key);
    for (auto& a : active)
        if (a.liveKey == key && a.releaseAt > at)
        {
            a.releaseAt = at;
            a.voice->endAt (at + a.releaseLen + .02);
            a.liveKey = 0;
        }
    for (auto& s : samplers)
        if (s.liveKey == key)
        {
            s.liveKey = 0;
            if (! s.gated || s.note.end <= at)
                continue;
            // A.smpRelease: the envelope's release starts now
            using PS = VoiceGraph::ParamSlot;
            for (auto& g : s.note.graphs)
            {
                auto& C = g->param (s.note.ck, PS::gain);
                const auto v = static_cast<float> (C.valueAt (at));
                C.cancelScheduledValues (at);
                C.setValueAtTime (v, at);
                C.linearRampToValueAtTime (0, at + s.rel);
                g->stop (s.note.src, at + s.rel + .02);
                g->endAt (at + s.rel + .02);
            }
            s.note.end = at + s.rel;
        }
}

void VoiceMixer::pluginParam (const juce::String& strip, const juce::String& slot, int index, double value, double t)
{
    juce::AudioProcessor* proc = nullptr;
    if (slot == "inst")
    {
        if (auto* pv = pluginOf (strip))
            proc = &pv->instance();
    }
    else if (auto* fx = mixer.findFx (strip == "g" ? juce::String ("master") : strip, slot))
        proc = &fx->instance();
    if (proc == nullptr)
        return;
    const auto& ps = proc->getParameters();
    if (index < 0 || index >= ps.size())
        return;
    auto it = std::upper_bound (paramChanges.begin(), paramChanges.end(), t, [] (double x, const ParamChange& c) { return x < c.t; });
    paramChanges.insert (it, { t, ps[index], static_cast<float> (value) });
}

PluginVoice* VoiceMixer::pluginOf (const juce::String& id) const
{
    if (plugins == nullptr)
        return nullptr;
    auto it = plugins->find (id);
    return it != plugins->end() ? it->second.get() : nullptr;
}

void VoiceMixer::stopPlugins (double at)
{
    if (plugins != nullptr)
        for (auto& [id, pv] : *plugins)
            pv->allNotesOff (at);
}

void VoiceMixer::livePanic (double at)
{
    stopPlugins (at);
    for (auto& [id, m] : monos)
        m.keys.clear();
    for (auto& a : active)
        if (a.liveKey != 0)
            liveOff (a.liveKey, at);
    for (auto& s : samplers)
        if (s.liveKey != 0)
        {
            s.liveKey = 0;
            sampler::cutNote (s.note, at, true);
        }
}

int VoiceMixer::liveNotes() const noexcept
{
    int n = 0;
    for (auto& a : active)
        n += a.liveKey != 0 ? 1 : 0;
    for (auto& s : samplers)
        n += s.liveKey != 0 ? 1 : 0;
    return n;
}

void VoiceMixer::audioClip (const juce::var& k, double pos, double nextT, double sd)
{
    if (fresh && freshPos >= 0 && pos != freshPos)
        fresh = false;
    if (fresh && freshPos < 0)
        freshPos = pos;
    const double L = model::clipLen (S, k), ks = js::toNumber (k, "s");
    if (pos + 1 <= ks || pos >= ks + L)
        return;
    const bool starts = ks >= pos && ks < pos + 1;
    if (! starts && ! fresh)
        return;
    const auto take = model::take (S, js::get (k, "a"));
    if (! js::truthy (take))
        return;
    const auto chId = js::get (take, "ch").toString();
    if (! js::truthy (model::chan (S, chId)))
        return;
    const auto audio = takeAudio ? takeAudio (js::get (take, "id").toString()) : vocals::VocalProcessor::shared().audioFor (js::get (take, "id").toString());
    if (audio == nullptr || audio->raw.empty())
        return;
    const double off0 = js::isNullish (js::get (k, "off")) ? 0 : js::toNumber (k, "off");
    const double off = off0 + (starts ? 0 : (pos - ks) * sd);
    double dur = model::clipSec (S, k) - (off - off0);
    if (dur <= .01 || off >= audio->seconds())
        return;
    const double when = std::max (starts ? nextT + (ks - pos) * sd : nextT, mixer.time());
    dur = std::min (dur, audio->seconds() - off);
    if (dur <= .005)
        return;
    clips.push_back ({ audio, chId, when, off, dur });
}

void VoiceMixer::stopClips (double at)
{
    for (auto& c : clips)
        c.stopAt = std::min (c.stopAt, at);
    fresh = true;
    freshPos = -1;
}

void VoiceMixer::cutSong (double at)
{
    stopGlides (at);
    for (auto& a : active)
        if (a.bendKey == 0 && a.releaseAt > at)
        {
            a.releaseAt = at;
            a.releaseLen = .02;
            a.voice->endAt (std::min (a.voice->endTime() - .05, at + .04));
        }
    for (auto& s : samplers)
        if (s.liveKey == 0 && s.note.end > at)
            sampler::cutNote (s.note, at, true);
    stopPlugins (at);
    stopClips (at);
}

void VoiceMixer::stopSamplers (double at)
{
    for (auto& s : samplers)
        if (s.note.end > at)
            sampler::cutNote (s.note, at, true);
}

SongRenderResult renderSong (const juce::var& project, const SongRenderOptions& o, const model::SoundCatalog& sounds)
{
    const auto S = model::forEngine (project);
    const juce::ScopedNoDenormals noDenormals; // as live playback: fading tails stay fast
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
    mixer.rawMaster = o.rawMaster;
    cx.noise = VoiceContext::makeNoise (sr, cx.random);

    Scheduler scheduler (sounds);
    scheduler.setProject (S);
    const auto range = scheduler.renderRange (o.what, o.repeats);
    constexpr double lead = .02;
    r.seconds = lead + (range.b - range.a) * sd + (o.tail ? 3 : .4);
    // the effects delay everything by the most any strip's chain delays it, plus the master's chain
    int fxDelay = 0;
    if (o.fx != nullptr)
    {
        int strips = 0, master = 0;
        for (auto& [id, ch] : *o.fx)
            (id == "master" ? master : strips) = std::max (id == "master" ? master : strips, ch.latency());
        fxDelay = strips + master;
    }
    // audio.js: syncE(true), then every strip's dk gain = base
    mixer.sync (S, 0, true);
    if (const auto* channels = js::get (S, "channels").getArray())
        for (auto& c : *channels)
            if (auto* s = mixer.findStrip (js::get (c, "id").toString()))
                s->dk.setValue (static_cast<float> (s->base()));

    if (o.probes != nullptr)
        mixer.forEachStrip ([&] (const juce::String& id, Strip& strip)
        {
            auto& p = (*o.probes)[id];
            p = std::make_unique<dsp::LoudnessMeter> (sr, false);
            strip.probe = p.get();
        });
    fxDelay += mixer.finishLatency();
    const auto length = static_cast<size_t> (std::ceil (r.seconds * sr)) + static_cast<size_t> (fxDelay);

    VoiceMixer voices (mixer, cx, sounds);
    voices.setProject (S);
    voices.setPlugins (o.plugins);
    mixer.setFx (o.fx);
    scheduler.scheduleRender (o.what, o.repeats, voices, lead);

    r.left.assign (length, 0.0f);
    r.right.assign (length, 0.0f);
    float* out[] = { r.left.data(), r.right.data() };
    size_t lastReport = 0;
    for (size_t offset = 0; offset < length && ! (o.stop != nullptr && *o.stop); offset += dsp::quantum)
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        const int n = static_cast<int> (std::min<size_t> (dsp::quantum, length - offset));
        {
            // where the song is, for the plug-ins
            const double at = range.a + (mixer.time() - lead) / sd;
            const double len = o.what == "pattern" ? js::toNumber (model::curPat (S), "len") : 0;
            auto& song = mixer.song;
            song.bpm = 15 / sd;
            song.playing = true;
            song.first = range.a;
            song.to = len;
            song.wrapped = len > 0 && at >= len;
            song.step = song.wrapped ? std::fmod (at, len) : at;
        }
        voices.buildVoices (n);
        const auto t1 = juce::Time::getHighResolutionTicks();
        voices.playQuantum (out, static_cast<int> (offset), n);
        if (o.quantumMs != nullptr)
        {
            o.quantumMs->push_back (static_cast<float> (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000));
            if (o.buildMs != nullptr)
                o.buildMs->push_back (static_cast<float> (juce::Time::highResolutionTicksToSeconds (t1 - t0) * 1000));
        }
        if (o.onProgress && offset - lastReport > length / 50)
        {
            lastReport = offset;
            o.onProgress (static_cast<double> (offset) / static_cast<double> (length));
        }
    }
    if (o.onProgress)
        o.onProgress (1.0);
    if (fxDelay > 0)
    {
        r.left.erase (r.left.begin(), r.left.begin() + fxDelay);
        r.right.erase (r.right.begin(), r.right.begin() + fxDelay);
    }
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
