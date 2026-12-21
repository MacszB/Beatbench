#include "engine/AscPreview.h"

#include "dsp/Oscillator.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <algorithm>
#include <cmath>

namespace bb::engine
{
namespace
{
using PS = VoiceGraph::ParamSlot;
double num (const juce::var& o, const char* k, double dflt)
{
    const auto v = js::get (o, k);
    return js::isNullish (v) ? dflt : js::toNumber (v);
}
} // namespace

void AscPreview::start (double now)
{
    if (running && ! stopping)
        return;
    running = true;
    stopping = false;
    outGain = 0;
    hits.clear();
    kicks.clear();
    past.clear();
    step = 0;
    nextT = now + .06;
    // the chord: C3 G3 C4 E4 G4, two saws each 12 cents apart, at .055 into a lowpass at 2600
    pad = std::make_unique<VoiceGraph> (sr, now);
    const auto amp = pad->gain (.055);
    const auto lp = pad->biquad (dsp::Biquad::Type::lowpass, 2600, 1);
    const auto saw = dsp::PeriodicWave::basic (dsp::PeriodicWave::Basic::sawtooth, sr);
    const int notes[] = { 48, 55, 60, 64, 67 };
    for (int k = 0; k < 5; ++k)
        for (int dt : { -6, 6 })
        {
            const auto o = pad->oscillator (saw, 440 * std::pow (2.0, (notes[k] - 69) / 12.0));
            pad->param (o, PS::detune).setValue (static_cast<float> (dt + k));
            pad->connect (o, amp);
            pad->start (o, now);
        }
    pad->connect (amp, lp);
    pad->connectOutput (lp);
    pad->finalize();
    // the split: two lowpass and two highpass Butterworths (Q -3.01 dB), a flat-summing pair
    for (int i = 0; i < 4; ++i)
    {
        split[i].prepare (sr, now);
        split[i].setType (i < 2 ? dsp::Biquad::Type::lowpass : dsp::Biquad::Type::highpass);
        split[i].Q.setValue (-3.0103f);
        split[i].frequency.setValue (180);
        split[i].reset();
    }
    splitFreq = 180;
}

void AscPreview::hit (double t, double lvl, double offset, double lenSeconds)
{
    // scpHit: moved by the timing (not before now); the last dip fades out over 3 ms as this one starts
    t = std::max (t + offset, clock);
    if (! hits.empty())
    {
        auto& prev = hits.back();
        if (prev.t < t)
        {
            prev.fadeAt = std::min (prev.fadeAt, t);
            prev.stopAt = std::min (prev.stopAt, t + .004);
        }
    }
    hits.push_back ({ t, lvl, lenSeconds });
    if (hits.size() > 16)
        hits.erase (hits.begin());
}

void AscPreview::schedule (double until, const juce::var& a, double sd, double lenSeconds)
{
    // scpTick: a kick every 4 steps; a dip on the kicks, or on the rhythm grid's steps
    const bool rhythm = js::get (a, "src").toString() == "rhythm";
    const auto steps = js::get (a, "steps");
    while (nextT < until)
    {
        const double t = nextT;
        const auto i = step;
        if (i % 4 == 0)
        {
            // scpKick: a sine from 150 down to 48 Hz over 110 ms, in over 3 ms, gone by 320 ms
            auto k = std::make_unique<VoiceGraph> (sr, clock);
            const auto o = k->oscillator (dsp::PeriodicWave::basic (dsp::PeriodicWave::Basic::sine, sr), 150);
            const auto g = k->gain (0);
            auto& f = k->param (o, PS::frequency);
            f.setValueAtTime (150, t);
            f.exponentialRampToValueAtTime (48, t + .11);
            auto& gg = k->param (g, PS::gain);
            gg.setValueAtTime (0, t);
            gg.linearRampToValueAtTime (.55f, t + .003);
            gg.exponentialRampToValueAtTime (.001f, t + .32);
            k->connect (o, g);
            k->connectOutput (g);
            k->start (o, t);
            k->stop (o, t + .34);
            k->finalize();
            kicks.push_back (std::move (k));
        }
        double v = i % 4 == 0 ? 1 : 0;
        if (rhythm)
            v = steps.isArray() && steps.size() > 0 ? js::toNumber (steps[static_cast<int> (i % 16)]) : 0;
        if (v > 0)
            hit (t, rhythm ? v : 1, num (a, "off", 0), lenSeconds);
        past.push_back ({ i, t });
        if (past.size() > 32)
            past.erase (past.begin());
        nextT += sd;
        ++step;
    }
}

void AscPreview::render (float* out, int n, double now, const juce::var& S, bool bypassed)
{
    if (! running || pad == nullptr)
        return;
    const auto a = model::ascOf (S);
    const double sd = model::stepSec (S);
    const double L = num (a, "len", 2) * sd;
    // the curve as an 8 kHz control signal (as the mixer makes it)
    const auto key = juce::JSON::toString (js::get (a, "curve"), true) + "|" + juce::String (L, 5);
    if (key != bufKey)
    {
        bufKey = key;
        bufLen = L;
        const auto pts = model::curvePoints (js::get (a, "curve"));
        const int len = std::max (2, static_cast<int> (std::ceil (L * 8000))), tail = static_cast<int> (std::ceil (.012 * 8000));
        buf.assign (static_cast<size_t> (len + tail), 0.0f);
        for (int i = 0; i < len; ++i)
            buf[static_cast<size_t> (i)] = static_cast<float> (model::ascCurve (pts, i / static_cast<double> (len - 1)) - 1);
        const float last = buf[static_cast<size_t> (len - 1)];
        for (int i = 0; i < tail; ++i)
            buf[static_cast<size_t> (len + i)] = last * (1 - (i + 1) / static_cast<float> (tail));
    }
    clock = now;
    if (! stopping)
        schedule (now + n / sr + .002, a, sd, L);

    // the settings, followed smoothly: depth (20 ms), band (10 ms), split (30 ms)
    const auto band = js::get (a, "band").toString();
    const int mode = band == "low" ? 1 : band == "high" ? 2 : 0;
    const double amt = bypassed ? 0 : num (a, "amt", .6);
    const double f = std::clamp (num (a, "xover", 180), 30.0, 8000.0);
    if (std::abs (f - splitFreq) > .01)
    {
        for (auto& b : split)
            b.frequency.setTargetAtTime (static_cast<float> (f), now, .03);
        splitFreq = f;
    }
    const double kBus = 1 - std::exp (-1 / (.02 * sr)), kBand = 1 - std::exp (-1 / (.01 * sr)), kOut = 1 - std::exp (-1 / (.03 * sr));

    float chord[dsp::quantum] {}, beat[dsp::quantum] {}, lo[dsp::quantum], hi[dsp::quantum];
    pad->process (chord, n);
    for (auto& k : kicks)
        k->process (beat, n);
    kicks.erase (std::remove_if (kicks.begin(), kicks.end(), [now, n, this] (const auto& k) { return k->endTime() < now + n / sr; }), kicks.end());
    {
        const float* in[] = { chord };
        float* o1[] = { lo };
        float* o2[] = { hi };
        split[0].process (in, o1, 1, n);
        split[1].process (o1, o1, 1, n);
        split[2].process (in, o2, 1, n);
        split[3].process (o2, o2, 1, n);
    }
    const double len = static_cast<double> (buf.size());
    for (int i = 0; i < n; ++i)
    {
        const double t = now + i / sr;
        double c = 0;
        for (auto& h : hits)
        {
            if (t < h.t || t >= h.stopAt)
                continue;
            const double x = (t - h.t) * 8000;
            if (x >= len - 1)
                continue;
            const auto k = static_cast<size_t> (x);
            const double fr = x - static_cast<double> (k);
            double g = t < h.t + .003 ? h.lvl * (t - h.t) / .003 : h.lvl;
            if (t >= h.fadeAt)
                g *= std::max (0.0, 1 - (t - h.fadeAt) / .003);
            c += (buf[k] * (1 - fr) + buf[k + 1] * fr) * g;
        }
        bus += (amt - bus) * kBus;
        wF += ((mode == 0 ? 1 : 0) - wF) * kBand;
        wL += ((mode == 1 ? 1 : 0) - wL) * kBand;
        wH += ((mode == 2 ? 1 : 0) - wH) * kBand;
        const double d = bus * c; // <= 0
        const double y = (lo[i] * (1 + wL * d) + hi[i] * (1 + wH * d)) * (1 + wF * d);
        outGain += ((stopping ? 0 : .9) - outGain) * kOut;
        out[i] += static_cast<float> ((y + beat[i]) * outGain);
    }
    const double end = now + n / sr;
    hits.erase (std::remove_if (hits.begin(), hits.end(), [end] (const Hit& h) { return h.stopAt < end || h.t + h.len + .02 < end - .01; }), hits.end());
    if (stopping && outGain < 1e-4)
    {
        running = false;
        pad.reset();
        kicks.clear();
        hits.clear();
    }
}

bool AscPreview::current (double t, double& phase, double& lvl) const noexcept
{
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)
        if (it->t <= t)
        {
            phase = (t - it->t) / std::max (1e-6, it->len);
            lvl = it->lvl;
            return phase < 1;
        }
    return false;
}

int AscPreview::stepAt (double t) const noexcept
{
    for (auto it = past.rbegin(); it != past.rend(); ++it)
        if (it->t <= t)
            return static_cast<int> (it->i % 16);
    return -1;
}
} // namespace bb::engine
