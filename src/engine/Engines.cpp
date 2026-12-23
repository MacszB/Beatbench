#include "engine/Engines.h"

#include "engine/Instruments.h"
#include "engine/Mixer.h" // driveCurve
#include "model/JsValue.h"

#include <cmath>
#include <map>
#include <mutex>

namespace bb::engine
{
namespace
{
using js::get;
using js::toNumber;
using js::truthy;
using Slot = VoiceGraph::ParamSlot;
using NodeId = VoiceGraph::NodeId;
using BT = dsp::Biquad::Type;
constexpr double pi = 3.14159265358979323846;
constexpr NodeId none = -1;

// P.k ?? d
double num (const juce::var& P, const char* k, double d)
{
    const auto v = get (P, k);
    return js::isNullish (v) ? d : toNumber (v);
}
// P.k || d
double orNum (const juce::var& P, const char* k, double d)
{
    const auto v = get (P, k);
    return truthy (v) ? toNumber (v) : d;
}
double at (const juce::var& arr, int i, double d = 0) // arr[i] ?? d
{
    if (! arr.isArray() || i >= arr.size() || js::isNullish (arr[i]))
        return d;
    return toNumber (arr[i]);
}
juce::String str (const juce::var& P, const char* k, const char* d) { return truthy (get (P, k)) ? get (P, k).toString() : juce::String (d); }

BT biquadType (const juce::String& s)
{
    if (s == "highpass") return BT::highpass;
    if (s == "bandpass") return BT::bandpass;
    if (s == "lowshelf") return BT::lowshelf;
    if (s == "highshelf") return BT::highshelf;
    if (s == "peaking") return BT::peaking;
    if (s == "notch") return BT::notch;
    if (s == "allpass") return BT::allpass;
    return BT::lowpass;
}

// Built-in, pulse (audio.js CW) and drawbar waves, built once per sample rate.
std::shared_ptr<const dsp::PeriodicWave> waveFor (const juce::String& type, double sr, const std::vector<double>* drawbars = nullptr)
{
    using Basic = dsp::PeriodicWave::Basic;
    if (type == "square") return dsp::PeriodicWave::basic (Basic::square, sr);
    if (type == "sawtooth") return dsp::PeriodicWave::basic (Basic::sawtooth, sr);
    if (type == "triangle") return dsp::PeriodicWave::basic (Basic::triangle, sr);
    if (type != "pulse25" && type != "pulse12" && drawbars == nullptr)
        return dsp::PeriodicWave::basic (Basic::sine, sr);

    static std::mutex lock;
    static std::map<juce::String, std::shared_ptr<const dsp::PeriodicWave>> cache;
    const auto key = type + "|" + juce::String (sr);
    const std::scoped_lock guard (lock);
    auto& w = cache[key];
    if (w == nullptr)
    {
        if (drawbars != nullptr)
        {
            // audio.js organ: im[DBH[i]] += db[i] / 8, 17 terms (drawbars as harmonics of half the note)
            static const int DBH[] = { 1, 3, 2, 4, 6, 8, 10, 12, 16 };
            std::vector<float> re (17, 0.0f), im (17, 0.0f);
            for (size_t i = 0; i < drawbars->size() && i < 9; ++i)
                im[static_cast<size_t> (DBH[i])] += static_cast<float> ((*drawbars)[i] / 8);
            w = dsp::PeriodicWave::create (re.data(), im.data(), 17, sr);
        }
        else
        {
            const double d = type == "pulse25" ? .25 : .125; // pulse(d): re[k] = 2/(k pi) sin(k pi d), 64 terms
            std::vector<float> re (64, 0.0f), im (64, 0.0f);
            for (int k = 1; k < 64; ++k)
                re[static_cast<size_t> (k)] = static_cast<float> (2 / (k * pi) * std::sin (k * pi * d));
            w = dsp::PeriodicWave::create (re.data(), im.data(), 64, sr);
        }
    }
    return w;
}

std::vector<float> crushCurve (double bits)
{
    const int n = 4096;
    const double L = std::pow (2.0, bits - 1);
    std::vector<float> c (n);
    for (int i = 0; i < n; ++i)
    {
        const double x = static_cast<double> (i) / (n - 1) * 2 - 1;
        c[static_cast<size_t> (i)] = static_cast<float> (js::jsRound (x * L) / L);
    }
    return c;
}

const std::vector<double>& mset (const juce::String& name)
{
    static const std::map<juce::String, std::vector<double>> sets {
        { "808", { 205.3, 304.4, 369.6, 522.7, 540, 800 } }, { "b", { 245, 306, 368, 451, 527, 712 } },
        { "cym", { 182, 271, 347, 433, 579, 716, 853 } },     { "cow", { 540, 800 } },
        { "jng", { 1170, 2380, 3640, 4890, 6050 } },
    };
    const auto it = sets.find (name);
    return it != sets.end() ? it->second : sets.at ("808");
}

double hash (double a, double b) { return Scheduler::hash (a, b); }

// ---------------------------------------------------------------------------
// audio.js vctx: everything an engine needs for one note.
struct X
{
    VoiceGraph& G;
    VoiceContext& cx;
    const model::SoundInfo& S;
    juce::var P;
    double sr, t, p, vel, T, tb, f0, r, rm, att, dur, end, bpm, bend;
    bool step;
    NodeId vo = none, out = none;

    dsp::AutomatedParam& prm (NodeId n, Slot s) { return G.param (n, s); }
    dsp::AutomatedParam& gainOf (NodeId n) { return G.param (n, Slot::gain); }
    dsp::AutomatedParam& freqOf (NodeId n) { return G.param (n, Slot::frequency); }
    dsp::AutomatedParam& detuneOf (NodeId n) { return G.param (n, Slot::detune); }

    NodeId bq (BT type, double f, double q = .7) { return G.biquad (type, std::min (f, 18000.0), q); }
    NodeId bq (const juce::String& type, double f, double q = .7) { return bq (biquadType (type), f, q); }

    NodeId osc (const juce::String& type, double f) { return G.oscillator (waveFor (type, sr), std::min (f, sr / 2 - 100)); }
    NodeId noise() { return G.bufferSource (cx.noise, true); }
    // X.gain(v = 0, to = X.out); `none` leaves it unconnected (c.createGain())
    NodeId gain (double v = 0, NodeId to = -2)
    {
        const auto g = G.gain (v);
        if (to == -2)
            to = out;
        if (to != none)
            G.connect (g, to);
        return g;
    }

    double hit (NodeId g, double peak, double d, double a = .0015, double hold = 0, std::optional<double> atTime = {})
    {
        const double at0 = atTime ? *atTime : t;
        const double pk = std::max (peak, 1e-4), t1 = at0 + a, t2 = t1 + hold, t3 = t2 + std::max (d, .004);
        auto& gp = gainOf (g);
        gp.setValueAtTime (0, at0);
        gp.linearRampToValueAtTime (static_cast<float> (pk), t1);
        if (hold != 0)
            gp.setValueAtTime (static_cast<float> (pk), t2);
        gp.exponentialRampToValueAtTime (static_cast<float> (pk * .001), t3);
        gp.linearRampToValueAtTime (0, t3 + .006);
        return t3 + .007;
    }

    double adsr (NodeId g, double peak, double a, double d, double s, double rr, double e)
    {
        const double pk = std::max (peak, 1e-4);
        auto& gp = gainOf (g);
        gp.setValueAtTime (0, t);
        gp.linearRampToValueAtTime (static_cast<float> (pk), t + a);
        gp.setTargetAtTime (static_cast<float> (pk * s), t + a, std::max (.002, d / 3));
        gp.setTargetAtTime (0, e, std::max (.002, rr / 3));
        return s != 0 ? e + std::max (.02, rr * 2) + .02 : std::min (e + std::max (.02, rr * 2), t + a + d * 2.4) + .03;
    }

    void bendTo (dsp::AutomatedParam& q, double base = 0, double dip = 0, double dipT = .05)
    {
        q.setValueAtTime (static_cast<float> (base + (bend != 0 ? 0 : dip * 100)), t);
        if (dip != 0 && bend == 0)
            q.setTargetAtTime (static_cast<float> (base), t, std::max (.003, dipT / 3));
        if (bend != 0)
            q.linearRampToValueAtTime (static_cast<float> (base + bend * 100), end);
    }

    void ns (NodeId n, double stop) // n.start(t, Math.random()); n.stop(stop)
    {
        G.start (n, t, cx.nextRandom());
        G.stop (n, stop);
    }

    // X.lfo(rate, depth, ...params): an oscillator through a gain into the params (caller starts it)
    NodeId lfo (double rate, double depth, std::initializer_list<std::pair<NodeId, Slot>> targets)
    {
        const auto o = osc ("sine", rate);
        const auto g = gain (depth, none);
        G.connect (o, g);
        for (auto& [n, s] : targets)
            G.connectParam (g, n, s);
        return o;
    }
    NodeId lfoTo (double rate, double depth, const std::vector<NodeId>& oscs, Slot s)
    {
        const auto o = osc ("sine", rate);
        const auto g = gain (depth, none);
        G.connect (o, g);
        for (auto n : oscs)
            G.connectParam (g, n, s);
        return o;
    }

    // X.trem(from, rate, depth) -> [tg, lfo]
    std::pair<NodeId, NodeId> trem (NodeId from, double rate, double depth)
    {
        const auto tg = gain (1 - depth / 2, none);
        G.connect (from, tg);
        return { tg, lfo (rate, depth / 2, { { tg, Slot::gain } }) };
    }

    void click (double lvl, const juce::var& ck, const juce::var& cf, const juce::var& cd)
    {
        const double cfv = truthy (cf) ? toNumber (cf) : 0, cdv = truthy (cd) ? toNumber (cd) : 0;
        if (ck.toString() == "noise")
        {
            const auto n = noise(), f = bq (BT::bandpass, cfv != 0 ? cfv : 3000, .9), g = gain();
            const double e = hit (g, lvl * .7, cdv != 0 ? cdv : .015, .0005);
            G.connect (n, f);
            G.connect (f, g);
            ns (n, e + .01);
        }
        else
        {
            const auto k = osc ("triangle", cfv != 0 ? cfv : 1400), g = gain();
            const double e = hit (g, lvl * .35, cdv != 0 ? cdv : .012, .0005);
            G.connect (k, g);
            G.start (k, t);
            G.stop (k, e + .01);
        }
    }

    void startStop (NodeId n, double a, double b)
    {
        G.start (n, a);
        G.stop (n, b);
    }
};

// ---------------------------------------------------------------------------
double engKick (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, d = num (P, "d", .45) * x.rm, f1 = num (P, "f1", 170) * x.r, f2 = num (P, "f2", 50) * x.r;
    const auto o = x.osc (str (P, "wav", "sine"), f1), g = x.gain();
    x.freqOf (o).setValueAtTime (static_cast<float> (f1), t);
    x.freqOf (o).setTargetAtTime (static_cast<float> (f2), t + .001, num (P, "pd", .035));
    x.bendTo (x.detuneOf (o));
    const double e = x.hit (g, vel, d, .002, orNum (P, "hold", 0));
    x.G.connect (o, g);
    x.startStop (o, t, e + .02);
    if (truthy (get (P, "click")))
        x.click (std::min (2.0, toNumber (P, "click") * x.tb) * vel, get (P, "ck"), get (P, "cf"), get (P, "cd"));
    if (truthy (get (P, "nl")))
    {
        const auto n = x.noise(), f = x.bq (BT::lowpass, orNum (P, "nf", 5000) * x.tb, .7), ng = x.gain();
        const double ne = x.hit (ng, toNumber (P, "nl") * vel, orNum (P, "nd", .04), .001);
        x.G.connect (n, f);
        x.G.connect (f, ng);
        x.ns (n, ne + .01);
    }
    if (truthy (get (P, "tail")))
    {
        const auto o2 = x.osc ("sine", f2), g2 = x.gain();
        const double te = x.hit (g2, toNumber (P, "tail") * vel, d * 1.3, .02);
        x.bendTo (x.detuneOf (o2));
        x.G.connect (o2, g2);
        x.startStop (o2, t, te + .01);
        return te + .01;
    }
    return e + .02;
}

double engE808 (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, f = x.f0, d = num (P, "d", 1.4) * x.rm, pk = num (P, "pk", 2), pd = num (P, "pd", .04);
    const auto g = x.gain();
    double stopT;
    if (x.step || truthy (get (P, "os")))
    {
        stopT = x.hit (g, vel, d, .002);
    }
    else
    {
        const double rel = .04 + .05 * x.rm, end = std::max (x.end, t + .03);
        auto& gp = x.gainOf (g);
        gp.setValueAtTime (0, t);
        gp.linearRampToValueAtTime (static_cast<float> (vel), t + .002);
        gp.setTargetAtTime (0, t + .002, d / 6.9);
        gp.setTargetAtTime (0, end, rel / 3);
        stopT = std::min (t + d * 1.1, end + rel * 2) + .02;
    }
    std::vector<NodeId> nodes;
    const auto layer = [&] (const juce::String& type, double lvl, double det, NodeId to)
    {
        const auto o = x.osc (type, f * pk);
        x.freqOf (o).setValueAtTime (static_cast<float> (f * pk), t);
        x.freqOf (o).setTargetAtTime (static_cast<float> (f), t + .001, pd);
        x.bendTo (x.detuneOf (o), det);
        const auto lg = x.gain (lvl, to);
        x.G.connect (o, lg);
        nodes.push_back (o);
    };
    layer (str (P, "wav", "sine"), 1, 0, g);
    if (truthy (get (P, "sub")))
        layer ("triangle", toNumber (P, "sub"), 0, g);
    if (truthy (get (P, "saw")))
    {
        const auto lp = x.bq (BT::lowpass, orNum (P, "sawf", 900) * x.tb, .8);
        x.G.connect (lp, g);
        layer ("sawtooth", toNumber (P, "saw") * .7, -orNum (P, "det", 10), lp);
        layer ("sawtooth", toNumber (P, "saw") * .7, orNum (P, "det", 10), lp);
    }
    for (auto o : nodes)
        x.startStop (o, t, stopT);
    if (truthy (get (P, "click")))
        x.click (toNumber (P, "click") * x.tb * vel, get (P, "ck"), get (P, "cf"), get (P, "cd"));
    return stopT;
}

double engSnare (X& x, const juce::var& P)
{
    const double t = x.t, r = x.r, vel = x.vel, rm = x.rm, tl = num (P, "tl", .6) * vel;
    double last = t + .05;
    if (tl > .001)
    {
        const double tf = num (P, "tf", 185) * r, td = num (P, "td", .11) * rm;
        const auto o = x.osc (str (P, "tw", "triangle"), tf * 1.1), g = x.gain();
        x.freqOf (o).setValueAtTime (static_cast<float> (tf * 1.1), t);
        x.freqOf (o).setTargetAtTime (static_cast<float> (truthy (get (P, "tf2")) ? toNumber (P, "tf2") * r : tf * .85), t + .001, num (P, "tpd", .04));
        const double e = x.hit (g, tl, td, .001);
        x.G.connect (o, g);
        x.startStop (o, t, e + .01);
        last = std::max (last, e + .01);
        if (truthy (get (P, "t2")))
        {
            const auto o2 = x.osc ("sine", tf * toNumber (P, "t2")), g2 = x.gain();
            const double e2 = x.hit (g2, tl * num (P, "t2l", .45), td * .8, .001);
            x.G.connect (o2, g2);
            x.startStop (o2, t, e2 + .01);
        }
    }
    const double nl = num (P, "nl", .7) * vel * (.7 + .5 * x.T);
    if (nl > .001)
    {
        const auto n = x.noise(), f = x.bq (str (P, "nt", "highpass"), num (P, "nf", 1800) * std::pow (2.0, (x.T - .6) * 1.5), num (P, "nq", .7)), g = x.gain();
        const double nd = num (P, "nd", .18) * rm;
        double e;
        if (truthy (get (P, "cl")))
        {
            auto& gp = x.gainOf (g);
            gp.setValueAtTime (0, t);
            const int cl = static_cast<int> (toNumber (P, "cl"));
            for (int i = 0; i < cl; ++i)
            {
                const double ti = t + i * .01;
                gp.linearRampToValueAtTime (static_cast<float> (nl), ti + .001);
                gp.exponentialRampToValueAtTime (static_cast<float> (nl * .15), ti + .008);
            }
            const double ts = t + toNumber (P, "cl") * .01;
            gp.linearRampToValueAtTime (static_cast<float> (nl * .9), ts + .001);
            gp.exponentialRampToValueAtTime (static_cast<float> (nl * .001), ts + nd);
            gp.setValueAtTime (0, ts + nd + .003);
            e = ts + nd + .005;
        }
        else
        {
            e = x.hit (g, nl, nd, num (P, "na", .001), orNum (P, "nh", 0));
        }
        x.G.connect (n, f);
        x.G.connect (f, g);
        x.ns (n, e + .01);
        last = std::max (last, e + .01);
    }
    if (truthy (get (P, "snap")))
    {
        const auto n = x.noise(), f = x.bq (BT::highpass, 5000, .7), g = x.gain();
        const double e = x.hit (g, toNumber (P, "snap") * vel, .008, .0005);
        x.G.connect (n, f);
        x.G.connect (f, g);
        x.ns (n, e + .01);
    }
    if (truthy (get (P, "rl")))
    {
        const auto n = x.noise(), f = x.bq (BT::bandpass, orNum (P, "rf", 4500), 1.5), g = x.gain();
        const double e = x.hit (g, toNumber (P, "rl") * vel, orNum (P, "rd", .25) * rm, .002);
        x.G.connect (n, f);
        x.G.connect (f, g);
        x.ns (n, e + .01);
        last = std::max (last, e + .01);
    }
    return last;
}

double engClap (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel;
    const auto n = x.noise(), f = x.bq (BT::bandpass, num (P, "bf", 1100) * std::pow (2.0, (x.T - .6) * 1.2) * std::min (x.r, 2.0), num (P, "q", 1.4)), g = x.gain();
    NodeId src = f;
    if (truthy (get (P, "hp")))
    {
        const auto h = x.bq (BT::highpass, toNumber (P, "hp"), .7);
        x.G.connect (f, h);
        src = h;
    }
    x.G.connect (n, f);
    x.G.connect (src, g);
    const int N = static_cast<int> (num (P, "n", 3));
    const double sp = num (P, "sp", .011), tail = num (P, "tail", .26) * x.rm;
    auto& gp = x.gainOf (g);
    gp.setValueAtTime (0, t);
    double at0 = t;
    for (int i = 0; i < N; ++i)
    {
        at0 = t + i * sp + (truthy (get (P, "jit")) ? (hash (i + 3, 17) - .5) * toNumber (P, "jit") : 0);
        at0 = std::max (at0, t + i * sp * .5);
        gp.linearRampToValueAtTime (static_cast<float> (vel), at0 + .001);
        gp.exponentialRampToValueAtTime (static_cast<float> (vel * .12), at0 + sp * .8);
    }
    const double ts = at0 + sp;
    gp.linearRampToValueAtTime (static_cast<float> (num (P, "tl", .8) * vel), ts + .001);
    gp.exponentialRampToValueAtTime (.0008f, ts + tail);
    gp.setValueAtTime (0, ts + tail + .01);
    x.ns (n, ts + tail + .04);
    double last = ts + tail + .04;
    if (truthy (get (P, "room")))
    {
        const auto n2 = x.noise(), lp = x.bq (BT::lowpass, 3000, .7), bp = x.bq (BT::bandpass, 1200, .6), g2 = x.gain();
        const double e = x.hit (g2, toNumber (P, "room") * vel * .5, num (P, "rd", .5) * x.rm, .012, 0, t + .008);
        x.G.connect (n2, bp);
        x.G.connect (bp, lp);
        x.G.connect (lp, g2);
        x.ns (n2, e + .01);
        last = std::max (last, e + .01);
    }
    return last;
}

double engMetal (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, tb = std::pow (2.0, (x.T - .6) * 1.2), d = num (P, "d", .05) * x.rm, a = num (P, "a", .0008);
    const auto env = [&] (NodeId g, double pk, double dd)
    {
        if (! truthy (get (P, "d1")))
            return x.hit (g, pk, dd, a);
        const double p0 = std::max (pk, 1e-4), t1 = t + a, t2 = t1 + toNumber (P, "d1"), t3 = t2 + dd;
        auto& gp = x.gainOf (g);
        gp.setValueAtTime (0, t);
        gp.linearRampToValueAtTime (static_cast<float> (p0), t1);
        gp.exponentialRampToValueAtTime (static_cast<float> (p0 * num (P, "l2", .3)), t2);
        gp.exponentialRampToValueAtTime (static_cast<float> (p0 * .001), t3);
        gp.linearRampToValueAtTime (0, t3 + .006);
        return t3 + .007;
    };
    const double ml = num (P, "ml", 1);
    double last = t + .02;
    if (ml > 0)
    {
        std::vector<double> set;
        if (get (P, "set").isArray())
            for (auto& v : *get (P, "set").getArray())
                set.push_back (toNumber (v));
        else
            set = mset (truthy (get (P, "set")) ? get (P, "set").toString() : juce::String ("808"));
        const double fs = num (P, "fs", 1) * std::min (x.r, 2.5);
        const auto mix = x.gain (1 / std::sqrt (static_cast<double> (set.size())), none);
        std::vector<NodeId> oscs;
        for (auto fr : set)
        {
            const auto o = x.osc (str (P, "w", "square"), fr * fs);
            x.G.connect (o, mix);
            oscs.push_back (o);
        }
        const auto bp = x.bq (BT::bandpass, num (P, "bp", 10000) * tb, num (P, "bq", 1)), hp = x.bq (BT::highpass, num (P, "hp", 7000) * tb, .7), g = x.gain();
        x.G.connect (mix, bp);
        x.G.connect (bp, hp);
        x.G.connect (hp, g);
        const double e = env (g, ml * vel, d);
        for (auto o : oscs)
            x.startStop (o, t, e + .01);
        last = std::max (last, e + .01);
    }
    if (truthy (get (P, "nl")))
    {
        const auto n = x.noise(), hp = x.bq (BT::highpass, num (P, "nhp", 8000) * tb, .7), g = x.gain();
        const double nd = js::isNullish (get (P, "nd")) ? num (P, "d", .05) : toNumber (P, "nd");
        const double e = env (g, toNumber (P, "nl") * vel, nd * x.rm);
        x.G.connect (n, hp);
        x.G.connect (hp, g);
        x.ns (n, e + .01);
        last = std::max (last, e + .01);
    }
    if (truthy (get (P, "bell")))
    {
        const auto bell = get (P, "bell");
        const auto o = x.osc ("sine", at (bell, 0) * std::min (x.r, 2.5)), g = x.gain();
        const double e = x.hit (g, at (bell, 1) * vel, at (bell, 2) * x.rm, .001);
        x.G.connect (o, g);
        x.startStop (o, t, e + .01);
        last = std::max (last, e + .01);
    }
    return last;
}

double engMembrane (X& x, const juce::var& P)
{
    const double t = x.t, r = x.r, vel = x.vel, d = num (P, "d", .4) * x.rm, f1 = num (P, "f1", 180) * r, f2 = num (P, "f2", 120) * r, pd = num (P, "pd", .08);
    const auto o = x.osc (str (P, "wav", "sine"), f1), g = x.gain();
    x.freqOf (o).setValueAtTime (static_cast<float> (f1), t);
    x.freqOf (o).setTargetAtTime (static_cast<float> (f2), t + .001, pd);
    x.bendTo (x.detuneOf (o));
    const double e = x.hit (g, vel, d, num (P, "a", .001));
    x.G.connect (o, g);
    x.startStop (o, t, e + .01);
    double last = e + .01;
    if (truthy (get (P, "p2")))
    {
        const double p2 = toNumber (P, "p2");
        const auto o2 = x.osc ("sine", f1 * p2), g2 = x.gain();
        x.freqOf (o2).setValueAtTime (static_cast<float> (f1 * p2), t);
        x.freqOf (o2).setTargetAtTime (static_cast<float> (f2 * p2), t + .001, pd);
        x.bendTo (x.detuneOf (o2));
        const double e2 = x.hit (g2, num (P, "l2", .3) * vel, num (P, "d2", d * .5) * x.rm, .001);
        x.G.connect (o2, g2);
        x.startStop (o2, t, e2 + .01);
        last = std::max (last, e2 + .01);
    }
    if (truthy (get (P, "nl")))
    {
        const auto n = x.noise(), f = x.bq (str (P, "nt", "bandpass"), orNum (P, "nf", 2500) * std::pow (2.0, (x.T - .6) * 1.2), num (P, "nq", 1)), g3 = x.gain();
        const double e3 = x.hit (g3, toNumber (P, "nl") * vel * std::min (1.6, x.tb), num (P, "nd", .02), .0005);
        x.G.connect (n, f);
        x.G.connect (f, g3);
        x.ns (n, e3 + .01);
        last = std::max (last, e3 + .01);
    }
    return last;
}

double engNoisy (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, tb = std::pow (2.0, (x.T - .6) * 1.2), sp = num (P, "sp", .012), a = num (P, "a", .005), d = num (P, "d", .08) * x.rm;
    const int N = static_cast<int> (num (P, "n", 1));
    const auto n = x.noise(), f = x.bq (str (P, "ft", "bandpass"), num (P, "f", 6000) * tb * std::min (x.r, 2.0), num (P, "q", 1));
    x.G.connect (n, f);
    double last = t;
    for (int i = 0; i < N; ++i)
    {
        const double at0 = std::max (t, t + i * sp + (truthy (get (P, "jit")) ? (hash (i + 1, orNum (P, "seed", 7)) - .5) * toNumber (P, "jit") : 0));
        const double lv = vel * (truthy (get (P, "ramp")) ? .3 + .7 * i / std::max (1, N - 1) : N > 1 ? .7 + .3 * hash (i + 5, 11) : 1);
        const auto g = x.gain();
        x.G.connect (f, g);
        last = std::max (last, x.hit (g, lv, d, a, 0, at0));
    }
    if (truthy (get (P, "tail")))
    {
        const auto g = x.gain();
        x.G.connect (f, g);
        last = std::max (last, x.hit (g, toNumber (P, "tail") * vel, num (P, "td", .2) * x.rm, .004));
    }
    if (truthy (get (P, "jl")))
    {
        const auto& set = mset ("jng");
        const auto mix = x.gain (.45, none), hp = x.bq (BT::highpass, orNum (P, "jhp", 6000), .7), g = x.gain();
        std::vector<NodeId> oscs;
        for (auto fr : set)
        {
            const auto o = x.osc ("square", fr * std::min (x.r, 2.0));
            x.G.connect (o, mix);
            oscs.push_back (o);
        }
        x.G.connect (mix, hp);
        x.G.connect (hp, g);
        const double e = x.hit (g, toNumber (P, "jl") * vel, num (P, "jd", .15) * x.rm, .001);
        for (auto o : oscs)
            x.startStop (o, t, e + .01);
        last = std::max (last, e);
    }
    x.ns (n, last + .02);
    return last + .02;
}

double engVa (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, f0 = x.f0;
    const auto chord = get (P, "ch").isArray() ? get (P, "ch") : juce::var (juce::Array<juce::var> { 0.0 });
    const double a = num (P, "a", .005) + x.att, d = num (P, "d", .3), s = num (P, "s", .7), r = num (P, "r", .2) * x.rm, end = std::max (x.end, t + a + .01);
    const auto cl = [] (double v) { return std::min (18000.0, std::max (30.0, v)); };
    const double cut0 = num (P, "cut", 1200) * std::pow (f0 / 261.63, num (P, "kt", .5)) * std::pow (2.0, (x.T - .6) * 3);
    const auto fil = x.G.biquad (biquadType (str (P, "ft", "lowpass")), 350, num (P, "q", 1));
    const auto amp = x.gain (1, none);
    std::vector<NodeId> mods;
    x.G.connect (fil, amp);
    NodeId tail = amp;
    if (get (P, "trem").isArray())
    {
        const auto [tg, l] = x.trem (amp, at (get (P, "trem"), 0), at (get (P, "trem"), 1));
        tail = tg;
        mods.push_back (l);
    }
    x.G.connect (tail, x.out);
    const double stopT = x.adsr (amp, num (P, "lvl", .3) * vel / std::sqrt (static_cast<double> (chord.size())), a, d, s, r, end);
    if (get (P, "wob").isArray())
    {
        const auto wob = get (P, "wob");
        const double lo = cl (cut0), hi = cl (cut0 * std::pow (2.0, at (wob, 1)));
        x.freqOf (fil).setValueAtTime (static_cast<float> ((lo + hi) / 2), t);
        mods.push_back (x.lfo (x.bpm / 60 / at (wob, 0), (hi - lo) / 2, { { fil, Slot::frequency } }));
    }
    else if (truthy (get (P, "fe")))
    {
        const double fa = num (P, "fa", .003), fe = toNumber (P, "fe");
        x.freqOf (fil).setValueAtTime (static_cast<float> (cl (cut0)), t);
        x.freqOf (fil).exponentialRampToValueAtTime (static_cast<float> (cl (cut0 * std::pow (2.0, fe))), t + fa);
        x.freqOf (fil).setTargetAtTime (static_cast<float> (cl (cut0 * std::pow (2.0, fe * num (P, "fs", 0)))), t + fa, std::max (.003, num (P, "fd", .3) / 3));
    }
    else
    {
        x.freqOf (fil).setValueAtTime (static_cast<float> (cl (cut0)), t);
    }
    struct Osc { NodeId id; double ph; };
    std::vector<Osc> oscs;
    const auto pdip = get (P, "pdip");
    const double dip = pdip.isArray() ? at (pdip, 0) : 0, dipT = pdip.isArray() ? at (pdip, 1) : 0;
    for (auto& ivv : *chord.getArray())
    {
        const double iv = toNumber (ivv);
        if (auto* os = get (P, "o").getArray())
            for (auto& spec : *os)
            {
                const auto w = spec[0].toString();
                const double semi = at (spec, 1, 0), cents = at (spec, 2, 0), lv = at (spec, 3, 1);
                const int n = static_cast<int> (orNum (P, "uni", 1));
                const double spr = orNum (P, "us", 0), fq = f0 * std::pow (2.0, (iv + semi) / 12);
                const auto g = x.gain (lv / std::sqrt (static_cast<double> (n)), fil);
                for (int k = 0; k < n; ++k)
                {
                    const auto o = x.osc (w, fq);
                    x.bendTo (x.detuneOf (o), cents + (n > 1 ? (static_cast<double> (k) / (n - 1) - .5) * 2 * spr : 0), dip, dipT);
                    x.G.connect (o, g);
                    oscs.push_back ({ o, n > 1 ? std::fmod (k * .618, 1.0) / fq : 0 });
                }
            }
        if (truthy (get (P, "sub")))
        {
            const auto o = x.osc ("sine", f0 * std::pow (2.0, iv / 12) / 2), g = x.gain (toNumber (P, "sub"), amp);
            x.bendTo (x.detuneOf (o), 0, dip, dipT);
            x.G.connect (o, g);
            oscs.push_back ({ o, 0 });
        }
    }
    if (truthy (get (P, "nz")))
    {
        const auto n = x.noise(), g = x.gain (toNumber (P, "nz"), fil);
        NodeId src = n;
        if (truthy (get (P, "nzf")))
        {
            const auto bf = x.bq (BT::bandpass, toNumber (P, "nzf"), .8);
            x.G.connect (n, bf);
            src = bf;
        }
        x.G.connect (src, g);
        x.ns (n, stopT);
    }
    if (get (P, "vib").isArray())
    {
        const auto vib = get (P, "vib");
        const double vr = at (vib, 0), vd = at (vib, 1), vdel = at (vib, 2, 0);
        const auto l = x.osc ("sine", vr), lg = x.gain (1, none);
        x.gainOf (lg).setValueAtTime (0, t + vdel);
        x.gainOf (lg).linearRampToValueAtTime (static_cast<float> (vd), t + vdel + .25);
        x.G.connect (l, lg);
        for (auto& o : oscs)
            x.G.connectParam (lg, o.id, Slot::detune);
        mods.push_back (l);
    }
    for (auto& o : oscs)
        x.startStop (o.id, t + o.ph, stopT);
    for (auto m : mods)
        x.startStop (m, t, stopT);
    return stopT;
}

double engFm (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, vs = num (P, "vs", .4);
    const auto chord = get (P, "ch").isArray() ? get (P, "ch") : juce::var (juce::Array<juce::var> { 0.0 });
    const double a = num (P, "a", .003) + x.att, d = num (P, "d", .8), s = num (P, "s", .3), r = num (P, "r", .25) * x.rm, end = std::max (x.end, t + a + .01);
    const auto amp = x.gain (1, none);
    std::vector<NodeId> mods, oscs;
    NodeId tail = amp;
    if (get (P, "trem").isArray())
    {
        const auto [tg, l] = x.trem (amp, at (get (P, "trem"), 0), at (get (P, "trem"), 1));
        tail = tg;
        mods.push_back (l);
    }
    x.G.connect (tail, x.out);
    const double stopT = x.adsr (amp, num (P, "lvl", .3) * vel / std::sqrt (static_cast<double> (chord.size())), a, d, s, r, end);
    const auto voice = [&] (double f, double det, double lv)
    {
        const double ti = std::pow (2.0, (x.T - .6) * 2) * (1 - vs + vs * vel * 1.15) * std::min (1.0, std::sqrt (2500 / f)), mr = num (P, "mr", 1), fm = f * mr;
        const auto car = x.osc (str (P, "wav", "sine"), f * num (P, "cr", 1)), mod = x.osc ("sine", fm), mg = x.gain (1, none);
        x.gainOf (mg).setValueAtTime (static_cast<float> (fm * num (P, "i0", 3) * ti), t);
        x.gainOf (mg).setTargetAtTime (static_cast<float> (fm * num (P, "i1", .5) * ti), t + .001, std::max (.005, num (P, "id", .3)));
        x.G.connect (mod, mg);
        x.G.connectParam (mg, car, Slot::frequency);
        x.bendTo (x.detuneOf (car), det);
        x.bendTo (x.detuneOf (mod), det);
        const auto lg = x.gain (lv, amp);
        x.G.connect (car, lg);
        oscs.push_back (car);
        oscs.push_back (mod);
        const auto m2v = get (P, "m2");
        if (m2v.isArray() && f * at (m2v, 0) < 16000)
        {
            const double r2 = at (m2v, 0), a0 = at (m2v, 1), a1 = at (m2v, 2, 0), dd = at (m2v, 3, .05), k = std::min (1.0, 4000 / (f * r2));
            const auto m2 = x.osc ("sine", f * r2), g2 = x.gain (1, none);
            x.gainOf (g2).setValueAtTime (static_cast<float> (f * r2 * a0 * ti * k), t);
            x.gainOf (g2).setTargetAtTime (static_cast<float> (f * r2 * a1 * ti * k), t + .001, std::max (.003, dd));
            x.G.connect (m2, g2);
            x.G.connectParam (g2, car, Slot::frequency);
            x.bendTo (x.detuneOf (m2), det);
            oscs.push_back (m2);
        }
    };
    for (auto& ivv : *chord.getArray())
    {
        const double f = x.f0 * std::pow (2.0, toNumber (ivv) / 12);
        voice (f, 0, 1);
        if (truthy (get (P, "det")))
            voice (f, toNumber (P, "det"), .7);
    }
    if (get (P, "vib").isArray())
    {
        const auto vib = get (P, "vib");
        const auto l = x.osc ("sine", at (vib, 0)), lg = x.gain (at (vib, 1), none);
        x.G.connect (l, lg);
        for (auto o : oscs)
            x.G.connectParam (lg, o, Slot::detune);
        mods.push_back (l);
    }
    for (auto o : oscs)
        x.startStop (o, t, stopT);
    for (auto m : mods)
        x.startStop (m, t, stopT);
    return stopT;
}

double engOrgan (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel;
    const auto chord = get (P, "ch").isArray() ? get (P, "ch") : juce::var (juce::Array<juce::var> { 0.0 });
    std::vector<double> db { 8, 8, 8, 0, 0, 0, 0, 0, 0 };
    if (auto* d = get (P, "db").getArray())
    {
        db.clear();
        for (auto& v : *d)
            db.push_back (toNumber (v));
    }
    juce::String key = "org:";
    for (size_t i = 0; i < db.size(); ++i)
        key << (i ? "," : "") << juce::String (db[i]);
    const auto wave = waveFor (key, x.sr, &db);
    const double a = num (P, "a", .006) + x.att, r = num (P, "r", .06) * x.rm, end = std::max (x.end, t + a + .01);
    const auto amp = x.gain (1, none), lp = x.bq (BT::lowpass, std::min (16000.0, num (P, "cut", 7000) * x.tb), .6);
    std::vector<NodeId> mods, oscs;
    x.G.connect (amp, lp);
    NodeId tail = lp;
    if (get (P, "trem").isArray())
    {
        const auto [tg, l] = x.trem (lp, at (get (P, "trem"), 0), at (get (P, "trem"), 1));
        tail = tg;
        mods.push_back (l);
    }
    x.G.connect (tail, x.out);
    const double lvl = num (P, "lvl", .3) * (.75 + .25 * vel) / std::sqrt (static_cast<double> (chord.size()));
    x.gainOf (amp).setValueAtTime (0, t);
    x.gainOf (amp).linearRampToValueAtTime (static_cast<float> (lvl), t + a);
    x.gainOf (amp).setTargetAtTime (0, end, std::max (.002, r / 3));
    const double stopT = end + std::max (.02, r * 2) + .02;
    for (auto& ivv : *chord.getArray())
    {
        const double f = x.f0 * std::pow (2.0, toNumber (ivv) / 12);
        const auto o = x.G.oscillator (wave, f / 2); // o.frequency.value = f / 2 (no X.osc clamp)
        x.bendTo (x.detuneOf (o));
        x.G.connect (o, amp);
        oscs.push_back (o);
        if (get (P, "perc").isArray())
        {
            const auto perc = get (P, "perc");
            const auto po = x.osc ("sine", f * at (perc, 0)), pg = x.gain (0, lp);
            const double e = x.hit (pg, at (perc, 1) * lvl, at (perc, 2) * x.rm, .002);
            x.bendTo (x.detuneOf (po));
            x.G.connect (po, pg);
            x.startStop (po, t, std::min (e, stopT) + .01);
        }
    }
    if (truthy (get (P, "click")))
    {
        const auto n = x.noise(), f = x.bq (BT::bandpass, 2500, .7), g = x.gain (0, lp);
        const double e = x.hit (g, toNumber (P, "click") * lvl, .012, .0005);
        x.G.connect (n, f);
        x.G.connect (f, g);
        x.ns (n, e + .01);
    }
    if (get (P, "vib").isArray())
        mods.push_back (x.lfoTo (at (get (P, "vib"), 0), at (get (P, "vib"), 1), oscs, Slot::detune));
    for (auto o : oscs)
        x.startStop (o, t, stopT);
    for (auto m : mods)
        x.startStop (m, t, stopT);
    return stopT;
}

// audio.js ksRender: Karplus-Strong into a buffer, cached per sound, pitch and tone.
std::shared_ptr<const dsp::AudioData> ksRender (double sr, double f, const juce::var& P, double T)
{
    const double dec = num (P, "dec", 2) * std::pow (261.63 / f, .35), len = std::min (num (P, "max", 4), dec * 1.05 + .05);
    const int n = std::max (256, static_cast<int> (std::floor (len * sr)));
    auto data = std::make_shared<dsp::AudioData>();
    data->sampleRate = sr;
    data->channels.assign (1, std::vector<float> (static_cast<size_t> (n)));
    auto& y = data->channels[0];
    const double s = num (P, "damp", .5);
    const double D = std::max (2.0, sr / f - s);
    const int N = static_cast<int> (std::floor (D));
    const double fr = D - N;
    std::uint32_t seed = static_cast<std::uint32_t> (static_cast<std::uint64_t> (js::jsRound (f * 100)) * 2654435761ull);
    const auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return seed / 4294967296.0 * 2 - 1; };
    const double br = std::max (.03, std::min (1.0, num (P, "br", .5) + (T - .6) * .8));
    std::vector<float> ex (static_cast<size_t> (N));
    double lp = 0, mean = 0;
    for (int i = 0; i < N; ++i)
    {
        lp += br * (rnd() - lp);
        ex[static_cast<size_t> (i)] = static_cast<float> (lp);
        mean += lp;
    }
    mean /= N;
    const int pk = truthy (get (P, "pk")) ? std::max (1, static_cast<int> (js::jsRound (toNumber (P, "pk") * N))) : 0;
    for (int i = N - 1; i >= 0; --i)
        ex[static_cast<size_t> (i)] = static_cast<float> (ex[static_cast<size_t> (i)] - mean
                                                          - (pk != 0 && i >= pk ? ex[static_cast<size_t> (i - pk)] - mean : 0) * .9);
    const double rho = std::pow (10.0, -3 / (dec * f));
    const auto atY = [&y] (int i) { return i >= 0 ? static_cast<double> (y[static_cast<size_t> (i)]) : 0.0; };
    for (int i = 0; i < n; ++i)
    {
        const double w = (1 - fr) * atY (i - N) + fr * atY (i - N - 1), w1 = (1 - fr) * atY (i - N - 1) + fr * atY (i - N - 2);
        y[static_cast<size_t> (i)] = static_cast<float> ((i < N ? ex[static_cast<size_t> (i)] : 0.0) + rho * ((1 - s) * w + s * w1));
    }
    double m = 0;
    for (auto v : y)
        m = std::max (m, std::abs (static_cast<double> (v)));
    const double k = m > 0 ? .9 / m : 1;
    const int fade = std::min (n, static_cast<int> (std::floor (sr * .02)));
    for (int i = 0; i < n; ++i)
        y[static_cast<size_t> (i)] = static_cast<float> (y[static_cast<size_t> (i)] * k * (i > n - fade ? static_cast<double> (n - i) / fade : 1.0));
    return data;
}

double engKs (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, pr = js::jsRound (x.p * 4) / 4, Tq = js::jsRound (x.T * 20) / 20;
    static std::mutex lock;
    static std::map<juce::String, std::shared_ptr<const dsp::AudioData>> cache;
    const auto key = x.S.name + "|" + juce::String (pr) + "|" + juce::String (Tq) + "|" + juce::String (x.sr);
    std::shared_ptr<const dsp::AudioData> buf;
    {
        const std::scoped_lock guard (lock);
        auto& slot = cache[key];
        if (slot == nullptr)
            slot = ksRender (x.sr, 440 * std::pow (2.0, (pr - 69) / 12), P, Tq);
        buf = slot;
        if (cache.size() > 400)
            cache.erase (cache.begin());
    }
    const auto src = x.G.bufferSource (buf, false);
    x.bendTo (x.detuneOf (src), (x.p - pr) * 100);
    const auto g = x.gain();
    const double lvl = num (P, "lvl", .5) * vel;
    x.gainOf (g).setValueAtTime (0, t);
    x.gainOf (g).linearRampToValueAtTime (static_cast<float> (lvl), t + .001 + x.att);
    double stopT = t + buf->length() / buf->sampleRate;
    if (truthy (get (P, "gate")) && ! x.step)
    {
        const double e = std::max (x.end, t + .02), rr = num (P, "r", .1) * x.rm;
        x.gainOf (g).setTargetAtTime (0, e, rr / 3);
        stopT = std::min (stopT, e + rr * 2 + .02);
    }
    NodeId into = g;
    if (truthy (get (P, "bod")))
    {
        const auto b = x.bq (BT::lowpass, toNumber (P, "bod") * x.tb, .9);
        x.G.connect (b, g);
        into = b;
    }
    x.G.connect (src, into);
    x.startStop (src, t, stopT + .01);
    return stopT + .01;
}

double engModal (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, f0 = x.f0, tbx = std::pow (2.0, (x.T - .6) * 1.5);
    const bool tremolo = get (P, "trem").isArray();
    const auto g = x.gain (1, tremolo ? none : x.out);
    NodeId lfo = none;
    if (tremolo)
    {
        const auto [tg, l] = x.trem (g, at (get (P, "trem"), 0), at (get (P, "trem"), 1));
        x.G.connect (tg, x.out);
        lfo = l;
    }
    double gateStop = std::numeric_limits<double>::infinity(), last = t + .03;
    if (truthy (get (P, "gate")) && ! x.step)
    {
        const double e = std::max (x.end, t + .03), rr = num (P, "r", .15) * x.rm;
        x.gainOf (g).setValueAtTime (1, t);
        x.gainOf (g).setTargetAtTime (0, e, rr / 3);
        gateStop = e + rr * 2 + .02;
    }
    const double lvl = num (P, "lvl", .3) * vel, a = num (P, "a", .0015) + x.att, ny = std::min (18000.0, x.sr / 2 - 500);
    juce::var modes = get (P, "m");
    if (! modes.isArray())
        modes = juce::Array<juce::var> { juce::var (juce::Array<juce::var> { 1.0, 1.0, 1.0 }) };
    int i = 0;
    for (auto& mode : *modes.getArray())
    {
        const double ratio = at (mode, 0), lv = at (mode, 1), dec = at (mode, 2);
        const double f = f0 * ratio;
        if (f > ny)
        {
            ++i;
            continue;
        }
        const double dd = dec * x.rm, L = lvl * lv * (i ? std::pow (tbx, std::min (i, 3)) * (.55 + .6 * vel) : 1);
        const int twin = truthy (get (P, "det")) && i == 0 ? 2 : 1;
        for (int k = 0; k < twin; ++k)
        {
            const auto o = x.osc ("sine", f), pg = x.gain (1, g);
            x.bendTo (x.detuneOf (o), k ? toNumber (P, "det") : 0);
            x.gainOf (pg).setValueAtTime (0, t);
            x.gainOf (pg).linearRampToValueAtTime (static_cast<float> (L / twin), t + a);
            x.gainOf (pg).setTargetAtTime (0, t + a, std::max (.003, dd / 6.9));
            const double so = std::min (t + a + dd * 1.05 + .02, gateStop);
            x.G.connect (o, pg);
            x.startStop (o, t, so);
            last = std::max (last, so);
        }
        ++i;
    }
    if (truthy (get (P, "st")))
    {
        const auto n = x.noise(), f = x.bq (BT::bandpass, std::min (16000.0, num (P, "sf", 3000) * tbx), 1), sg = x.gain (0, g);
        const double e = x.hit (sg, toNumber (P, "st") * lvl, num (P, "sd", .012), .0005);
        x.G.connect (n, f);
        x.G.connect (f, sg);
        x.ns (n, e + .01);
    }
    if (lfo != none)
        x.startStop (lfo, t, last + .01);
    return last;
}

double engVox (X& x, const juce::var& P)
{
    struct F { double f, amp, bw; };
    static const std::map<juce::String, std::vector<F>> VOW {
        { "a", { { 730, 1, 90 }, { 1090, .5, 110 }, { 2440, .22, 160 } } }, { "e", { { 530, 1, 80 }, { 1840, .45, 110 }, { 2480, .25, 160 } } },
        { "i", { { 270, 1, 60 }, { 2290, .5, 110 }, { 3010, .35, 160 } } }, { "o", { { 570, 1, 80 }, { 840, .55, 90 }, { 2410, .12, 150 } } },
        { "u", { { 300, 1, 60 }, { 870, .3, 80 }, { 2240, .08, 140 } } },  { "m", { { 250, 1, 70 }, { 1000, .06, 120 }, { 2500, .03, 180 } } },
    };
    const double t = x.t, vel = x.vel, sh = num (P, "sh", 1) * std::pow (2.0, (x.T - .6) * .3);
    const auto chord = get (P, "ch").isArray() ? get (P, "ch") : juce::var (juce::Array<juce::var> { 0.0 });
    const double a = num (P, "a", .05) + x.att, d = num (P, "d", .3), s = num (P, "s", .85), r = num (P, "r", .25) * x.rm, end = std::max (x.end, t + a + .01);
    const auto amp = x.gain (1, x.out), src = x.gain (1, none);
    const double stopT = x.adsr (amp, num (P, "lvl", .3) * vel / std::sqrt (static_cast<double> (chord.size())), a, d, s, r, end);
    const auto vit = VOW.find (get (P, "v").toString());
    for (auto& [F0, am, bw] : vit != VOW.end() ? vit->second : VOW.at ("a"))
    {
        const double fq = std::min (F0 * sh, 16000.0);
        const auto f = x.bq (BT::bandpass, fq, fq / bw * num (P, "q", 1)), fg = x.gain (am * 4, amp);
        x.G.connect (src, f);
        x.G.connect (f, fg);
    }
    struct Osc { NodeId id; double ph; };
    std::vector<Osc> oscs;
    std::vector<NodeId> mods;
    if (get (P, "src").toString() != "none")
        for (auto& ivv : *chord.getArray())
        {
            const int n = static_cast<int> (orNum (P, "uni", 1));
            const double spr = orNum (P, "us", 0), fq = x.f0 * std::pow (2.0, toNumber (ivv) / 12);
            const auto g = x.gain (1 / std::sqrt (static_cast<double> (n)), src);
            for (int k = 0; k < n; ++k)
            {
                const auto o = x.osc (str (P, "src", "sawtooth"), fq);
                x.bendTo (x.detuneOf (o), n > 1 ? (static_cast<double> (k) / (n - 1) - .5) * 2 * spr : 0);
                x.G.connect (o, g);
                oscs.push_back ({ o, n > 1 ? std::fmod (k * .618, 1.0) / fq : 0 });
            }
        }
    if (truthy (get (P, "nz")))
    {
        const auto n = x.noise(), g = x.gain (toNumber (P, "nz"), src);
        x.G.connect (n, g);
        x.ns (n, stopT);
    }
    // P.vib === undefined ? [5.5, 15, .2] : P.vib
    const auto vib = js::has (P, "vib") ? get (P, "vib") : juce::var (juce::Array<juce::var> { 5.5, 15.0, .2 });
    if (truthy (vib) && ! oscs.empty())
    {
        const double vr = at (vib, 0), vd = at (vib, 1), vdel = at (vib, 2, 0);
        const auto l = x.osc ("sine", vr), lg = x.gain (1, none);
        x.gainOf (lg).setValueAtTime (0, t + vdel);
        x.gainOf (lg).linearRampToValueAtTime (static_cast<float> (vd), t + vdel + .25);
        x.G.connect (l, lg);
        for (auto& o : oscs)
            x.G.connectParam (lg, o.id, Slot::detune);
        mods.push_back (l);
    }
    for (auto& o : oscs)
        x.startStop (o.id, t + o.ph, stopT);
    for (auto m : mods)
        x.startStop (m, t, stopT);
    return stopT;
}

// audio.js vinylBuf: crackle, a seeded noise bed with clicks, cached per rate and length.
std::shared_ptr<const dsp::AudioData> vinylBuf (double sr, double sec)
{
    static std::mutex lock;
    static std::map<juce::String, std::shared_ptr<const dsp::AudioData>> cache;
    const std::scoped_lock guard (lock);
    auto& b = cache[juce::String (sr) + ":" + juce::String (sec)];
    if (b != nullptr)
        return b;
    const int n = static_cast<int> (std::floor (sec * sr));
    auto data = std::make_shared<dsp::AudioData>();
    data->sampleRate = sr;
    data->channels.assign (1, std::vector<float> (static_cast<size_t> (n)));
    auto& y = data->channels[0];
    std::uint32_t seed = 99;
    double lp = 0;
    const auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return seed / 4294967296.0; };
    for (int i = 0; i < n; ++i)
    {
        lp += .02 * ((rnd() * 2 - 1) - lp);
        y[static_cast<size_t> (i)] = static_cast<float> (lp * .25);
    }
    const int clicks = static_cast<int> (std::floor (sec * 14));
    for (int k = 0; k < clicks; ++k)
    {
        const int at0 = static_cast<int> (std::floor (rnd() * (n - 400)));
        const double ampv = (rnd() < .1 ? .9 : .25) * (rnd() < .5 ? 1 : -1), dk = 20 + rnd() * 120;
        for (int j = 0; j < 400; ++j)
            y[static_cast<size_t> (at0 + j)] = static_cast<float> (y[static_cast<size_t> (at0 + j)] + ampv * std::exp (-j / dk) * (j % 2 ? -.6 : 1));
    }
    for (int i = 0; i < std::min (static_cast<double> (n), sr * .05); ++i)
    {
        y[static_cast<size_t> (i)] = static_cast<float> (y[static_cast<size_t> (i)] * (i / (sr * .05)));
        y[static_cast<size_t> (n - 1 - i)] = static_cast<float> (y[static_cast<size_t> (n - 1 - i)] * (i / (sr * .05)));
    }
    b = data;
    return b;
}

double engFx (X& x, const juce::var& P)
{
    const double t = x.t, vel = x.vel, r = x.r, beat = 60 / x.bpm, L = std::max (.05, num (P, "len", 4) * beat);
    const auto cl = [] (double v) { return std::min (18000.0, std::max (30.0, v)); };
    const auto swell = [&] (NodeId g, bool up, double len)
    {
        auto& gp = x.gainOf (g);
        if (up)
        {
            gp.setValueAtTime (.0001f, t);
            gp.exponentialRampToValueAtTime (static_cast<float> (vel), t + len);
            gp.linearRampToValueAtTime (0, t + len + .03);
        }
        else
        {
            gp.setValueAtTime (static_cast<float> (vel), t);
            gp.exponentialRampToValueAtTime (.0001f, t + len);
            gp.setValueAtTime (0, t + len + .01);
        }
        return t + len + .05;
    };
    const auto saws = [&] (NodeId to, double up, double len)
    {
        std::vector<NodeId> out;
        const double ms[] = { 1, 1.006, .994, 2 };
        for (int i = 0; i < 4; ++i)
        {
            const auto o = x.osc ("sawtooth", 261.63 * r * ms[i]), g = x.gain (orNum (P, "saw", .6) * (i == 3 ? .4 : .5), to);
            x.detuneOf (o).setValueAtTime (0, t);
            x.detuneOf (o).linearRampToValueAtTime (static_cast<float> (up * 100), t + len);
            x.G.connect (o, g);
            out.push_back (o);
        }
        return out;
    };
    double end = t + .5;
    const auto k = get (P, "k").toString();
    if (k == "riser" || k == "down")
    {
        const bool up = k == "riser";
        const auto g = x.gain(), f = x.bq (str (P, "ft", "bandpass"), cl (num (P, "f1", 400)), num (P, "q", 1.2));
        x.freqOf (f).setValueAtTime (static_cast<float> (cl (num (P, "f1", 400))), t);
        x.freqOf (f).exponentialRampToValueAtTime (static_cast<float> (cl (num (P, "f2", 9000))), t + L);
        x.G.connect (f, g);
        const double e = swell (g, up, L);
        std::vector<NodeId> nodes;
        if (num (P, "nl", 1) > 0)
        {
            const auto n = x.noise(), ng = x.gain (num (P, "nl", 1), f);
            x.G.connect (n, ng);
            x.ns (n, e);
        }
        if (truthy (get (P, "saw")))
        {
            const auto lp = x.bq (BT::lowpass, cl (up ? 600 : 6000), .8);
            x.freqOf (lp).setValueAtTime (static_cast<float> (cl (up ? 600 : 6000)), t);
            x.freqOf (lp).exponentialRampToValueAtTime (static_cast<float> (cl (up ? 7000 : 400)), t + L);
            x.G.connect (lp, g);
            nodes = saws (lp, orNum (P, "up", 0), L);
        }
        for (auto o : nodes)
            x.startStop (o, t, e);
        end = e;
    }
    else if (k == "roll")
    {
        const auto n = x.noise(), f = x.bq (BT::bandpass, 1900, .8);
        x.G.connect (n, f);
        std::vector<double> times;
        const double seg = L / 4;
        const int rates[] = { 2, 4, 8, 16 };
        for (int si = 0; si < 4; ++si)
            for (double xx = 0; xx < seg - 1e-4; xx += beat / rates[si])
                times.push_back (si * seg + xx);
        for (auto at0 : times)
        {
            const auto g = x.gain();
            x.G.connect (f, g);
            x.hit (g, vel * (.25 + .75 * at0 / L), .06, .001, 0, t + at0);
        }
        x.ns (n, t + L + .1);
        end = t + L + .1;
    }
    else if (k == "subdrop")
    {
        const auto o = x.osc ("sine", num (P, "f1", 120) * r), g = x.gain();
        x.freqOf (o).setValueAtTime (static_cast<float> (num (P, "f1", 120) * r), t);
        x.freqOf (o).exponentialRampToValueAtTime (static_cast<float> (num (P, "f2", 28) * r), t + L);
        x.gainOf (g).setValueAtTime (0, t);
        x.gainOf (g).linearRampToValueAtTime (static_cast<float> (vel), t + .01);
        x.gainOf (g).setTargetAtTime (0, t + .01, L / 3);
        x.G.connect (o, g);
        x.startStop (o, t, t + L * 1.2 + .05);
        end = t + L * 1.2 + .05;
    }
    else if (k == "impact" || k == "explode")
    {
        const bool boom = k == "impact";
        const double d = num (P, "d", 2.5) * x.rm;
        const auto o = x.osc ("sine", num (P, "f1", 120) * r), g = x.gain();
        x.freqOf (o).setValueAtTime (static_cast<float> (num (P, "f1", 120) * r), t);
        x.freqOf (o).setTargetAtTime (static_cast<float> (num (P, "f2", 35) * r), t + .001, num (P, "pd", .15));
        const double e = x.hit (g, vel * (boom ? 1 : .6), boom ? d : d * .5, .003);
        x.G.connect (o, g);
        x.startStop (o, t, e + .01);
        end = e + .01;
        const auto n = x.noise(), lp = x.bq (BT::lowpass, boom ? 5000 : 7000, .7), ng = x.gain();
        x.freqOf (lp).setValueAtTime (boom ? 5000.0f : 7000.0f, t);
        x.freqOf (lp).exponentialRampToValueAtTime (boom ? 200.0f : 150.0f, t + d * (boom ? .5 : .9));
        const double ne = x.hit (ng, num (P, "nl", boom ? .7 : 1) * vel, boom ? d * .6 : d, .005);
        x.G.connect (n, lp);
        x.G.connect (lp, ng);
        x.ns (n, ne + .01);
        end = std::max (end, ne + .01);
        if (truthy (get (P, "ml")))
        {
            const auto mix = x.gain (.4, none), hp = x.bq (BT::highpass, 2500, .7), mg = x.gain();
            std::vector<NodeId> os;
            for (auto fr : mset ("cym"))
            {
                const auto xo = x.osc ("square", fr * 1.3);
                x.G.connect (xo, mix);
                os.push_back (xo);
            }
            x.G.connect (mix, hp);
            x.G.connect (hp, mg);
            const double me = x.hit (mg, toNumber (P, "ml") * vel, d * .7, .002);
            for (auto xo : os)
                x.startStop (xo, t, me + .01);
            end = std::max (end, me + .01);
        }
        if (truthy (get (P, "sub")))
        {
            const auto s2 = x.osc ("sine", 60 * r), sg = x.gain();
            x.freqOf (s2).setValueAtTime (static_cast<float> (60 * r), t);
            x.freqOf (s2).exponentialRampToValueAtTime (static_cast<float> (25 * r), t + d);
            const double se = x.hit (sg, toNumber (P, "sub") * vel * .7, d, .01);
            x.G.connect (s2, sg);
            x.startStop (s2, t, se + .01);
            end = std::max (end, se + .01);
        }
    }
    else if (k == "whoosh" || k == "sweep")
    {
        const double lo = cl (num (P, "f1", 500)), hi = cl (num (P, "f2", 6000)), pk = t + L * .6;
        const auto n = x.noise(), f = x.bq (BT::bandpass, lo, num (P, "q", 1.5)), g = x.gain();
        x.freqOf (f).setValueAtTime (static_cast<float> (lo), t);
        x.freqOf (f).exponentialRampToValueAtTime (static_cast<float> (hi), pk);
        x.freqOf (f).exponentialRampToValueAtTime (static_cast<float> (lo), t + L);
        auto& gp = x.gainOf (g);
        gp.setValueAtTime (.0001f, t);
        gp.exponentialRampToValueAtTime (static_cast<float> (vel), pk);
        gp.exponentialRampToValueAtTime (.0001f, t + L);
        gp.setValueAtTime (0, t + L + .01);
        x.G.connect (n, f);
        x.G.connect (f, g);
        x.ns (n, t + L + .05);
        end = t + L + .05;
    }
    else if (k == "zap")
    {
        const double d = num (P, "d", .15) * x.rm;
        const auto o = x.osc (str (P, "w", "square"), num (P, "f1", 3000) * r), g = x.gain();
        x.freqOf (o).setValueAtTime (static_cast<float> (num (P, "f1", 3000) * r), t);
        x.freqOf (o).exponentialRampToValueAtTime (static_cast<float> (std::max (20.0, num (P, "f2", 80) * r)), t + d);
        const double e = x.hit (g, vel, d, .001);
        x.G.connect (o, g);
        x.startStop (o, t, e + .01);
        end = e + .01;
    }
    else if (k == "revcym")
    {
        const auto g = x.gain(), hp = x.bq (BT::highpass, 4000, .7);
        x.G.connect (hp, g);
        x.gainOf (g).setValueAtTime (.0001f, t);
        x.gainOf (g).exponentialRampToValueAtTime (static_cast<float> (vel), t + L);
        x.gainOf (g).setTargetAtTime (0, t + L, .01);
        const double stop = t + L + .1;
        const bool mlOff = js::has (P, "ml") && toNumber (P, "ml") == 0; // P.ml === 0
        const auto n = x.noise(), ng = x.gain (mlOff ? 1 : .5, hp);
        x.G.connect (n, ng);
        x.ns (n, stop);
        if (! mlOff)
        {
            const auto mix = x.gain (.4, none), bp = x.bq (BT::bandpass, 7000, .7);
            for (auto fr : mset ("cym"))
            {
                const auto o = x.osc ("square", fr * std::min (r, 2.0));
                x.G.connect (o, mix);
                x.startStop (o, t, stop);
            }
            x.G.connect (mix, bp);
            x.G.connect (bp, hp);
        }
        end = stop;
    }
    else if (k == "vinyl" || k == "hiss")
    {
        const auto g = x.gain();
        const double fade = std::min (.4, L / 4);
        auto& gp = x.gainOf (g);
        gp.setValueAtTime (0, t);
        gp.linearRampToValueAtTime (static_cast<float> (vel), t + fade);
        gp.setValueAtTime (static_cast<float> (vel), t + L - fade);
        gp.linearRampToValueAtTime (0, t + L);
        if (k == "vinyl")
        {
            const auto s = x.G.bufferSource (vinylBuf (x.sr, std::min (16.0, std::ceil (L))), true);
            x.G.connect (s, g);
            x.startStop (s, t, t + L + .02);
        }
        else
        {
            const auto n = x.noise(), lp = x.bq (BT::lowpass, 6000, .7), hp = x.bq (BT::highpass, 400, .7), ng = x.gain (.3, g);
            x.G.connect (n, lp);
            x.G.connect (lp, hp);
            x.G.connect (hp, ng);
            x.ns (n, t + L + .02);
        }
        end = t + L + .02;
    }
    else if (k == "glitch")
    {
        const double sl = beat / 4;
        const int cnt = std::max (1, static_cast<int> (js::jsRound (L / sl)));
        const double seed = orNum (P, "seed", 3);
        for (int i = 0; i < cnt; ++i)
        {
            const double h = hash (i + 1, seed), at0 = t + i * sl;
            const int kind = static_cast<int> (std::floor (h * 3));
            if (kind == 2)
                continue;
            const auto g = x.gain();
            const double len = sl * (hash (i + 9, 5) < .5 ? .5 : .9);
            auto& gp = x.gainOf (g);
            gp.setValueAtTime (0, at0);
            gp.linearRampToValueAtTime (static_cast<float> (vel * .8), at0 + .002);
            gp.setValueAtTime (static_cast<float> (vel * .8), at0 + len - .004);
            gp.linearRampToValueAtTime (0, at0 + len);
            if (kind == 0)
            {
                const auto o = x.osc ("square", (200 + 1800 * hash (i + 4, 2)) * r);
                x.G.connect (o, g);
                x.startStop (o, at0, at0 + len + .01);
            }
            else
            {
                const auto n = x.noise(), f = x.bq (BT::bandpass, 800 + 6000 * hash (i + 2, 8), 2);
                x.G.connect (n, f);
                x.G.connect (f, g);
                x.G.start (n, at0, x.cx.nextRandom());
                x.G.stop (n, at0 + len + .01);
            }
        }
        end = t + L + .02;
    }
    else if (k == "siren" || k == "horn" || k == "spin")
    {
        const bool horn = k == "horn", spin = k == "spin";
        const auto g = x.gain(), lp = x.bq (spin ? BT::bandpass : BT::lowpass, spin ? 600 : horn ? 2200 : 4000, spin ? 3 : .8);
        std::vector<NodeId> oscs;
        x.G.connect (lp, g);
        const double e = x.hit (g, vel, horn ? .12 : .1, .01, L);
        if (horn)
        {
            const double ms[] = { 1, 1.5, 2 };
            for (int i = 0; i < 3; ++i)
                for (double dc : { -7.0, 7.0 })
                {
                    const auto o = x.osc ("sawtooth", 466 * r * ms[i]);
                    x.detuneOf (o).setValueAtTime (static_cast<float> (dc - 200), t);
                    x.detuneOf (o).setTargetAtTime (static_cast<float> (dc), t, .02);
                    const auto og = x.gain (i ? .3 : .5, lp);
                    x.G.connect (o, og);
                    oscs.push_back (o);
                }
        }
        else if (spin)
        {
            const auto o = x.osc ("sawtooth", 220 * r), n = x.noise(), ng = x.gain (.5, lp);
            x.G.connect (n, ng);
            x.ns (n, e + .02);
            x.freqOf (o).setValueAtTime (static_cast<float> (220 * r), t);
            x.freqOf (o).exponentialRampToValueAtTime (static_cast<float> (900 * r), t + L);
            x.G.connect (o, lp);
            oscs.push_back (o);
            const auto l = x.osc ("sine", 3), lg = x.gain (500, none);
            x.freqOf (l).setValueAtTime (3, t);
            x.freqOf (l).exponentialRampToValueAtTime (28, t + L);
            x.G.connect (l, lg);
            x.G.connectParam (lg, lp, Slot::frequency);
            x.freqOf (lp).setValueAtTime (900, t);
            oscs.push_back (l);
        }
        else
        {
            const double lo = num (P, "f1", 600) * r, hi = num (P, "f2", 1300) * r;
            const auto o = x.osc (str (P, "w", "sawtooth"), (lo + hi) / 2), l = x.osc ("sine", num (P, "rate", 2.5)), lg = x.gain ((hi - lo) / 2, none);
            x.G.connect (l, lg);
            x.G.connectParam (lg, o, Slot::frequency);
            x.G.connect (o, lp);
            oscs.push_back (o);
            oscs.push_back (l);
        }
        for (auto o : oscs)
            x.startStop (o, t, e + .01);
        end = e + .01;
    }
    else if (k == "coin" || k == "power")
    {
        std::vector<std::pair<double, double>> seq;
        if (k == "coin")
            seq = { { 988, 0 }, { 1319, .08 } };
        else
        {
            const double fs[] = { 523, 659, 784, 1047, 1319, 1568, 2093 };
            for (int i = 0; i < 7; ++i)
                seq.push_back ({ fs[i], i * .05 });
        }
        const auto o = x.osc ("square", seq[0].first * r), g = x.gain();
        const double endT = t + seq.back().second + (k == "coin" ? .35 : .12);
        for (auto& [f, at0] : seq)
            x.freqOf (o).setValueAtTime (static_cast<float> (f * r), t + at0);
        auto& gp = x.gainOf (g);
        gp.setValueAtTime (0, t);
        gp.linearRampToValueAtTime (static_cast<float> (vel * .6), t + .002);
        gp.setValueAtTime (static_cast<float> (vel * .6), t + seq.back().second);
        gp.exponentialRampToValueAtTime (.001f, endT);
        gp.setValueAtTime (0, endT + .003);
        x.G.connect (o, g);
        x.startStop (o, t, endT + .01);
        end = endT + .01;
    }
    return end;
}

// A recorded instrument (not in the web app). P.z lists its recordings: [note, cents to correct by, the velocity it
// plays up to, file, loop start, loop end]; P.play says how: "pluck" rings until the note ends, "hold" repeats its
// loop while the note is held, "hit" plays through, its recordings taking turns so no two hits are the same.
double engReal (X& x, const juce::var& P)
{
    const auto* zones = get (P, "z").getArray();
    if (zones == nullptr || zones->isEmpty())
        return x.t;
    const auto how = str (P, "play", "pluck");
    // the softest layer that reaches this velocity, then its nearest recording
    double top = 1e9, last = 0;
    for (auto& z : *zones)
    {
        last = std::max (last, at (z, 2));
        if (at (z, 2) >= x.vel)
            top = std::min (top, at (z, 2));
    }
    top = std::min (top, last);
    std::vector<const juce::var*> near;
    double best = 1e9;
    for (auto& z : *zones)
        if (at (z, 2) == top)
        {
            const double d = std::abs (at (z, 0) - x.p);
            if (how != "hit" && d < best)
            {
                near.clear();
                best = d;
            }
            if (how == "hit" || d == best)
                near.push_back (&z);
        }
    const auto& z = *near[near.size() > 1 ? static_cast<size_t> (x.cx.turns[x.S.id]++) % near.size() : 0];
    const auto data = Instruments::shared().find (z[3].toString());
    if (data == nullptr)
        return x.t;

    const double t = x.t, cents = (x.p - at (z, 0)) * 100 + at (z, 1), length = data->length() / data->sampleRate;
    const bool hold = how == "hold";
    const auto src = x.G.bufferSource (data, hold);
    if (hold)
    {
        x.G.source (src).loopStart = at (z, 4);
        x.G.source (src).loopEnd = at (z, 5);
    }
    x.bendTo (x.detuneOf (src), cents);
    const auto g = x.gain();
    x.gainOf (g).setValueAtTime (0, t);
    x.gainOf (g).linearRampToValueAtTime (static_cast<float> (x.vel), t + .001 + x.att);
    // (played lower it lasts longer; a bend moves that a little, and past its end a recording is silent anyway)
    double stopT = hold ? 1e9 : t + length / std::pow (2.0, (cents + std::min (0.0, x.bend) * 100) / 1200);
    if (how != "hit")
    {
        // a step of the rack lets strings and keys ring on for a moment, as the synthesized ones do
        const double e = std::max (x.step && ! hold ? t + 1.2 : x.end, t + .03 + x.att), rr = num (P, "rel", .1) * x.rm;
        x.gainOf (g).setTargetAtTime (0, e, std::max (.004, rr / 3));
        stopT = std::min (stopT, e + rr * 2.2 + .03);
    }
    // the Tone knob: darker below the middle, brighter above, as on the sampler
    NodeId into = g;
    if (x.T < .57)
    {
        into = x.bq (BT::lowpass, 250 * std::pow (2.0, std::max (0.0, x.T) / .57 * 6.3), .6);
        x.G.connect (into, g);
    }
    else if (x.T > .63)
    {
        into = x.bq (BT::highshelf, 4500);
        x.gainOf (into).setValue (static_cast<float> ((x.T - .6) / .4 * 10));
        x.G.connect (into, g);
    }
    x.G.connect (src, into);
    x.startStop (src, t, stopT + .01);
    return stopT + .01;
}

using Engine = double (*) (X&, const juce::var&);
const std::map<juce::String, Engine>& engines()
{
    static const std::map<juce::String, Engine> m {
        { "kick", engKick }, { "e808", engE808 }, { "snare", engSnare }, { "clap", engClap }, { "metal", engMetal },
        { "membrane", engMembrane }, { "noisy", engNoisy }, { "va", engVa }, { "fm", engFm }, { "organ", engOrgan },
        { "ks", engKs }, { "modal", engModal }, { "vox", engVox }, { "fx", engFx },
        { "real", engReal },
    };
    return m;
}
} // namespace

juce::StringArray engineNames()
{
    juce::StringArray names;
    for (auto& [n, e] : engines())
        names.add (n);
    return names;
}

std::unique_ptr<VoiceGraph> makeEngineVoice (const juce::var& ch, const model::SoundInfo& S, const NoteTrigger& note, double p, double now,
                                             VoiceContext& cx)
{
    const auto it = engines().find (S.engine);
    if (it == engines().end())
        return nullptr;

    const double sr = cx.sampleRate;
    auto graph = std::make_unique<VoiceGraph> (sr, now);
    const auto& P = S.params;
    const double T = note.tone ? *note.tone : (js::isNullish (get (ch, "tone")) ? .6 : toNumber (ch, "tone"));
    const double relv = js::isNullish (get (ch, "rel")) ? 1.0 / 3 : toNumber (ch, "rel");
    const double attv = truthy (get (ch, "att")) ? toNumber (ch, "att") : 0;
    X x { *graph, cx, S, P, sr, note.time, p, note.velocity, T, std::pow (2.0, (T - .6) * 2), 440 * std::pow (2.0, (p - 69) / 12),
          std::pow (2.0, (p - S.root) / 12), .5 + 1.5 * relv, attv * attv * .8, std::max (note.duration, .02), 0, 120, note.bend, note.step };
    x.end = x.t + x.dur;
    if (cx.bpm > 0)
        x.bpm = cx.bpm;

    // vo: the voice's level (S.g), then the post-stage inserted in front of it: vhp, vlp, crush, sat
    x.vo = graph->gain (1);
    graph->param (x.vo, Slot::gain).setValueAtTime (static_cast<float> (S.gain), x.t);
    graph->connectOutput (x.vo);
    NodeId head = x.vo;
    const auto ins = [&] (NodeId n) { graph->connect (n, head); head = n; };
    if (truthy (get (P, "vhp")))
        ins (x.bq (BT::highpass, toNumber (P, "vhp"), .7));
    if (truthy (get (P, "vlp")))
        ins (x.bq (BT::lowpass, toNumber (P, "vlp"), .7));
    if (truthy (get (P, "crush")))
        ins (graph->shaper (crushCurve (toNumber (P, "crush")), dsp::WaveShaper::Oversample::none));
    if (truthy (get (P, "sat")))
        ins (graph->shaper (driveCurve (std::min (1.0, toNumber (P, "sat"))), dsp::WaveShaper::Oversample::x2));
    x.out = head;

    const double end = it->second (x, P);
    // trig(): the voice fades out over its last 20 ms
    if (end > x.t + .03)
    {
        graph->param (x.vo, Slot::gain).setValueAtTime (static_cast<float> (S.gain), end - .02);
        graph->param (x.vo, Slot::gain).linearRampToValueAtTime (0, end - .002);
    }
    graph->finalize();
    return graph;
}
} // namespace bb::engine
