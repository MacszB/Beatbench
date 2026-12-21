#include "sampler/SamplerVoice.h"

#include "model/JsValue.h"
#include "sampler/Stretch.h"

#include <cmath>
#include <map>
#include <mutex>

namespace bb::sampler
{
namespace
{
double num (const juce::var& o, const char* key, double def)
{
    const auto v = js::get (o, key);
    if (js::isNullish (v))
        return def;
    const double d = js::toNumber (v);
    return std::isfinite (d) ? d : def;
}
double dbLin (double d) { return std::pow (10.0, d / 20); }

// samples.js bufFor with a smoothed loop: the end of the loop fades into what comes just before its
// start, so jumping back joins up without a click. Made once per setting and kept (the newest 24).
std::vector<std::shared_ptr<const dsp::AudioData>> crossfaded (const std::vector<std::shared_ptr<const dsp::AudioData>>& chans, const juce::String& id, double sr,
                                                               double la, double lb, double xf)
{
    static std::mutex m;
    static std::map<juce::String, std::pair<std::vector<std::shared_ptr<const dsp::AudioData>>, juce::uint32>> cache;
    const auto key = id + "|" + juce::String (la, 5) + "|" + juce::String (lb, 5) + "|" + juce::String (xf, 3);
    std::lock_guard<std::mutex> g (m);
    if (auto it = cache.find (key); it != cache.end())
    {
        it->second.second = juce::Time::getMillisecondCounter();
        return it->second.first;
    }
    const int len = chans[0]->length(), ia = static_cast<int> (std::lround (la * len)), ib = static_cast<int> (std::lround (lb * len));
    const int n = std::min ({ static_cast<int> (std::lround (xf * sr)), ia, ib - ia });
    if (n < 8)
        return chans;
    std::vector<std::shared_ptr<const dsp::AudioData>> out;
    for (const auto& c : chans)
    {
        auto d = std::make_shared<dsp::AudioData> (*c);
        const auto& x = c->channels[0];
        auto& o = d->channels[0];
        for (int i = 0; i < n; ++i)
        {
            const double w = (i + 1.0) / (n + 1.0);
            const auto j = static_cast<size_t> (ib - n + i), k = static_cast<size_t> (ia - n + i);
            o[j] = static_cast<float> (x[j] * std::cos (w * juce::MathConstants<double>::halfPi) + x[k] * std::sin (w * juce::MathConstants<double>::halfPi));
        }
        out.push_back (std::move (d));
    }
    cache[key] = { out, juce::Time::getMillisecondCounter() };
    while (cache.size() > 24)
        cache.erase (std::min_element (cache.begin(), cache.end(), [] (const auto& p, const auto& q) { return p.second.second < q.second.second; }));
    return out;
}
} // namespace

double fitBeats (const juce::var& m, double regSec, double bpm)
{
    const double b = num (js::get (m, "fit"), "beats", 0);
    if (b == 0)
        return 0;
    if (b > 0)
        return b;
    const double beats = regSec / (60 / (bpm > 0 ? bpm : 120));
    if (! (beats > 0))
        return 0;
    return std::clamp (std::pow (2.0, std::round (std::log2 (beats))), .25, 64.0);
}

double peakIn (const Sample& v, double a, double b)
{
    const int i0 = std::max (0, static_cast<int> (std::floor (a * v.length))), i1 = std::min (v.length, static_cast<int> (std::ceil (b * v.length)));
    double m = 0;
    for (size_t c = 0; c < v.channels.size(); ++c)
    {
        const auto& x = v.channels[c]->channels[0];
        int i = i0;
        while (i < i1)
        {
            if (i % Sample::block == 0 && i + Sample::block <= i1)
            {
                const auto bi = static_cast<size_t> (i / Sample::block);
                m = std::max (m, static_cast<double> (std::max (-v.blockMin[c][bi], v.blockMax[c][bi])));
                i += Sample::block;
            }
            else
                m = std::max (m, static_cast<double> (std::abs (x[static_cast<size_t> (i++)])));
        }
    }
    return m;
}

std::optional<Play> smpPlay (const juce::var& ch, double bpm, SampleStore& store)
{
    const auto m = js::get (ch, "smp");
    const auto sid = js::get (m, "sid");
    if (! js::truthy (sid))
        return std::nullopt;
    const bool rev = js::truthy (js::get (m, "rev"));
    auto e = store.find (sid.toString(), rev);
    if (e == nullptr)
        return std::nullopt;
    const double s = num (m, "s", 0), en = num (m, "e", 1), la = num (m, "la", s), lb = num (m, "lb", en);
    const double dur0 = e->seconds(), reg0 = std::max (1e-3, (en - s) * dur0), beats = fitBeats (m, reg0, bpm);
    double k = 1, rate0 = 1;
    if (beats > 0)
    {
        const double want = beats * 60 / (bpm > 0 ? bpm : 120);
        if (js::get (js::get (m, "fit"), "mode").toString() == "resample")
            rate0 = reg0 / want;
        else
            k = std::clamp (want / reg0 * std::pow (2.0, (num (ch, "tune", 0) + num (m, "fine", 0) / 100) / 12), .25, 4.0);
    }
    const auto sl = js::get (m, "sl");
    const bool sliced = js::truthy (js::get (sl, "on"));
    Play P;
    // stretched to fit (it keeps the pitch); while that is being made, a stretch for a nearby tempo
    // sped up or slowed down a little, or the sample itself resampled to fit (samples.js smpPlay)
    auto chans = e->channels;
    double D = e->seconds();
    juce::String variant = e->sid + (rev ? "|1" : "|0");
    if (std::abs (k - 1) >= 1e-4)
    {
        auto& sc = StretchCache::shared();
        auto st = sc.get (*e, rev, k);
        if (st == nullptr)
            if (auto near = sc.nearest (e->sid, rev, k))
            {
                st = near;
                rate0 = near->k / k;
                k = near->k;
            }
        if (st != nullptr)
        {
            chans = st->channels;
            D = st->seconds;
            variant << "|" << juce::String (k, 4);
        }
        else
        {
            rate0 = 1 / k;
            k = 1;
        }
    }
    const double xf = num (m, "xf", 0);
    const bool lp = js::truthy (js::get (m, "loop")) && xf > 0 && ! sliced;
    P.channels = lp ? crossfaded (chans, variant, e->sampleRate, la, lb, xf * k) : chans;
    P.D = D;
    double amp = dbLin (num (m, "gain", 0));
    if (js::truthy (js::get (m, "norm")))
        if (const double pk = peakIn (*e, s, en); pk > 1e-4)
            amp *= std::min (30.0, .95 / pk);
    P.a = s * P.D;
    P.b = en * P.D;
    P.la = la * P.D;
    P.lb = lb * P.D;
    P.loop = js::truthy (js::get (m, "loop")) && lb - la > .0005 && ! sliced;
    P.fi = num (m, "fi", 0) * k;
    P.fo = num (m, "fo", 0) * k;
    P.amp = amp;
    P.root = static_cast<int> (num (m, "root", 60));
    P.fine = num (m, "fine", 0);
    const auto env = js::get (m, "env");
    P.env = { js::truthy (js::get (env, "on")), num (env, "a", 0), num (env, "d", .3), num (env, "s", 1), num (env, "r", .15) };
    P.cut = js::truthy (js::get (m, "cut"));
    P.rate0 = rate0;
    P.k = k;
    const auto flt = js::get (m, "flt");
    const auto ft = js::get (flt, "type").toString();
    if (ft == "lp" || ft == "hp" || ft == "bp")
    {
        const double res = num (flt, "res", .15);
        P.filter = std::make_pair (ft == "lp" ? dsp::Biquad::Type::lowpass : ft == "hp" ? dsp::Biquad::Type::highpass : dsp::Biquad::Type::bandpass,
                                   std::make_pair (20 * std::pow (1000.0, std::clamp (num (flt, "cut", 1), 0.0, 1.0)), ft == "bp" ? .5 + res * 14 : res * 22));
    }
    if (sliced)
    {
        std::vector<double> cuts { s };
        if (auto* pts = js::get (sl, "pts").getArray())
            for (auto& x : *pts)
                cuts.push_back (js::toNumber (x));
        cuts.push_back (en);
        for (size_t i = 0; i + 1 < cuts.size(); ++i)
            P.slices.emplace_back (cuts[i] * P.D, cuts[i + 1] * P.D);
    }
    return P;
}

std::optional<SamplerNote> makeNote (const juce::var& ch, double t, std::optional<double> p, double dur, double vel, double bend, std::optional<double> tone,
                                     double now, double sr, double bpm, const NoteOptions& o, SampleStore& store)
{
    const auto P = smpPlay (ch, bpm, store);
    if (! P)
        return std::nullopt;
    double a = P->a, b = P->b, semis = 0;
    const double note = p.value_or (P->root);
    if (! P->slices.empty())
    {
        const long idx = std::lround (note - P->root);
        if (idx < 0 || idx >= static_cast<long> (P->slices.size()))
            return std::nullopt;
        std::tie (a, b) = P->slices[static_cast<size_t> (idx)];
    }
    else
        semis = note - P->root;
    if (o.from)
        a = std::clamp (*o.from * P->D, a, b - .002);
    const double rate = std::clamp (std::pow (2.0, (semis + num (ch, "tune", 0) + P->fine / 100) / 12) * P->rate0, 1.0 / 64, 64.0);
    const bool loop = P->loop && P->lb > a + .001;
    const auto& env = P->env;
    const bool gate = env.on || loop || o.hold;
    const double span = (b - a) / rate;
    const double rel = env.on ? std::max (.004, env.r) : .012, tr = t + std::max (.005, dur);
    double end = gate ? tr + rel : t + span;
    if (! loop)
        end = std::min (end, t + span);
    if (o.max > 0)
        end = std::min (end, t + o.max);

    SamplerNote out;
    out.t = t;
    out.end = end;
    out.rate = rate;
    out.a = a;
    out.b = b;
    out.la = P->la;
    out.lb = P->lb;
    out.D = P->D;
    out.loop = loop;
    out.cut = P->cut || o.solo;
    const double velGain = (.3 + .7 * std::clamp (vel, 0.0, 1.2)) / .93, amp = P->amp * velGain;
    const double T = tone.value_or (num (ch, "tone", .6));
    using PS = engine::VoiceGraph::ParamSlot;
    for (const auto& data : P->channels)
    {
        auto g = std::make_unique<engine::VoiceGraph> (sr, now);
        const auto src = g->bufferSource (data, loop);
        if (loop)
        {
            g->source (src).loopStart = P->la;
            g->source (src).loopEnd = P->lb;
        }
        g->param (src, PS::playbackRate).setValue (static_cast<float> (rate));
        if (bend != 0)
        {
            g->param (src, PS::detune).setValueAtTime (0, t);
            g->param (src, PS::detune).linearRampToValueAtTime (static_cast<float> (bend * 100), tr);
        }
        const auto fg = g->gain (1), eg = g->gain (1), ck = g->gain (1);
        g->connect (src, fg);
        g->connect (fg, eg);
        g->connect (eg, ck);
        // fades over the sample itself: in at its start; out at the end of the part that plays (one-shots)
        const double fi = std::max (.0015, P->fi / rate), fo = std::max (.003, P->fo / rate);
        auto& F = g->param (fg, PS::gain);
        F.setValueAtTime (0, t);
        F.linearRampToValueAtTime (1, t + std::min (fi, span * .9));
        if (! loop)
        {
            const double fe = t + span, fs = std::max (t + std::min (fi, span * .9) + .0005, fe - fo);
            F.setValueAtTime (1, fs);
            F.linearRampToValueAtTime (0, fe);
        }
        // the envelope: attack, decay to the sustain level while the note is held, then release
        auto& E = g->param (eg, PS::gain);
        if (env.on)
        {
            const double A0 = std::max (.001, env.a), tau = std::max (.001, env.d) / 3, S = std::clamp (env.s, 0.0, 1.0);
            E.setValueAtTime (0, t);
            if (tr <= t + A0)
                E.linearRampToValueAtTime (static_cast<float> (amp * (tr - t) / A0), tr);
            else
            {
                E.linearRampToValueAtTime (static_cast<float> (amp), t + A0);
                E.setTargetAtTime (static_cast<float> (amp * S), t + A0, tau);
                E.setValueAtTime (static_cast<float> (amp * S + amp * (1 - S) * std::exp (-(tr - t - A0) / tau)), tr);
            }
            E.linearRampToValueAtTime (0, tr + rel);
        }
        else if (gate)
        {
            E.setValueAtTime (static_cast<float> (amp), t);
            E.setValueAtTime (static_cast<float> (amp), tr);
            E.linearRampToValueAtTime (0, tr + rel);
        }
        else
            E.setValueAtTime (static_cast<float> (amp), t);
        auto& C = g->param (ck, PS::gain);
        C.setValueAtTime (1, t);
        if (o.max > 0 && end < (gate ? tr + rel : t + span) - .001)
        {
            C.setValueAtTime (1, std::max (t, end - .05));
            C.linearRampToValueAtTime (0, end);
        }
        auto head = ck;
        const auto ins = [&] (engine::VoiceGraph::NodeId n)
        {
            g->connect (head, n);
            head = n;
        };
        if (P->filter)
            ins (g->biquad (P->filter->first, std::min (P->filter->second.first, sr / 2 - 200), P->filter->second.second));
        if (T < .57)
            ins (g->biquad (dsp::Biquad::Type::lowpass, std::min (250 * std::pow (2.0, T / .57 * 6.3), 18000.0), .6));
        else if (T > .63)
        {
            const auto f = g->biquad (dsp::Biquad::Type::highshelf, 4500, .7);
            g->param (f, PS::gain).setValue (static_cast<float> ((T - .6) / .4 * 10));
            ins (f);
        }
        g->connectOutput (head);
        g->start (src, t, a);
        g->stop (src, end + .02);
        g->finalize();
        out.src = src;
        out.ck = ck;
        out.graphs.push_back (std::move (g));
    }
    return out;
}

std::pair<std::vector<float>, std::vector<float>> renderNote (const juce::var& ch, std::optional<double> pitch, double dur, double vel, double sr, double bpm,
                                                              const NoteOptions& o, SampleStore& store, NoteInfo* info)
{
    auto n = makeNote (ch, .005, pitch, dur, vel, 0, std::nullopt, 0, sr, bpm, o, store);
    if (! n)
        return {};
    if (info != nullptr)
        *info = { n->t, n->end, n->rate, n->a, n->b, n->la, n->lb, n->D, n->loop };
    const auto len = static_cast<size_t> (std::ceil ((n->end + .03) * sr));
    std::vector<float> l (len, 0.0f), r (len, 0.0f);
    for (size_t g = 0; g < n->graphs.size(); ++g)
    {
        auto& y = g == 0 ? l : r;
        for (size_t i = 0; i < len; i += dsp::quantum)
            n->graphs[g]->process (y.data() + i, static_cast<int> (std::min<size_t> (dsp::quantum, len - i)));
    }
    if (n->graphs.size() == 1)
        r = l;
    return { std::move (l), std::move (r) };
}

void cutNote (SamplerNote& n, double at, bool stopFade)
{
    using PS = engine::VoiceGraph::ParamSlot;
    for (auto& g : n.graphs)
    {
        auto& C = g->param (n.ck, PS::gain);
        if (stopFade)
        {
            // audio.js fadeOut: from the level now, down with a 4 ms time constant
            const auto v = static_cast<float> (C.valueAt (at));
            C.cancelScheduledValues (at);
            C.setValueAtTime (v, at);
            C.setTargetAtTime (0, at, .004);
            g->stop (n.src, at + .03);
            g->endAt (at + .03);
        }
        else
        {
            C.setValueAtTime (1, at);
            C.linearRampToValueAtTime (0, at + .008);
            g->stop (n.src, at + .01);
            g->endAt (at + .01);
        }
    }
    n.end = at + (stopFade ? .03 : .01);
}
} // namespace bb::sampler
