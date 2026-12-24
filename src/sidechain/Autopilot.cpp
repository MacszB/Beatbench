#include "sidechain/Autopilot.h"

#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>

namespace bb::sidechain
{
namespace
{
double num (const juce::var& o, const char* k, double def)
{
    const auto v = js::get (o, k);
    return js::isNullish (v) ? def : js::toNumber (v);
}
struct Spec
{
    std::vector<double> P;
    double sr = 22050, rms = 0;
    int N = 2048;
};
// the average spectrum of the parts of a signal that make sound, and their level (spec)
std::optional<Spec> spec (const std::vector<float>& x, double sr)
{
    constexpr int N = 2048, hop = 1024;
    Spec S;
    S.sr = sr;
    S.P.assign (N / 2 + 1, 0.0);
    juce::dsp::FFT fft (11);
    std::vector<float> buf (2 * N);
    int fr = 0;
    double e2 = 0, n2 = 0;
    for (size_t s = 0; s + N <= x.size(); s += hop)
    {
        double e = 0;
        for (int i = 0; i < N; ++i)
            e += x[s + static_cast<size_t> (i)] * x[s + static_cast<size_t> (i)];
        if (e / N < 1e-7)
            continue;
        e2 += e;
        n2 += N;
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i)
            buf[static_cast<size_t> (i)] = x[s + static_cast<size_t> (i)] * static_cast<float> (.5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * i / N));
        fft.performRealOnlyForwardTransform (buf.data(), true);
        for (int i = 0; i <= N / 2; ++i)
            S.P[static_cast<size_t> (i)] += static_cast<double> (buf[static_cast<size_t> (2 * i)]) * buf[static_cast<size_t> (2 * i)]
                                          + static_cast<double> (buf[static_cast<size_t> (2 * i + 1)]) * buf[static_cast<size_t> (2 * i + 1)];
        ++fr;
    }
    if (fr == 0)
        return std::nullopt;
    S.rms = std::sqrt (e2 / n2);
    return S;
}
double bandE (const Spec& S, double f1, double f2)
{
    double e = 0;
    const int lo = std::max (1, static_cast<int> (std::floor (f1 / S.sr * S.N))), hi = std::min (S.N / 2, static_cast<int> (std::ceil (f2 / S.sr * S.N)));
    for (int i = lo; i <= hi; ++i)
        e += S.P[static_cast<size_t> (i)];
    return e;
}
std::vector<double> thirds (const Spec& S)
{
    std::vector<double> b;
    for (int k = 0; k < 24; ++k)
        b.push_back (bandE (S, 31.5 * std::pow (2.0, k / 3.0), 31.5 * std::pow (2.0, (k + 1) / 3.0)));
    double t = 0;
    for (auto v : b)
        t += v;
    if (t <= 0)
        t = 1e-12;
    for (auto& v : b)
        v /= t;
    return b;
}
std::vector<double> blur (const std::vector<double>& b)
{
    std::vector<double> o (b.size());
    for (size_t i = 0; i < b.size(); ++i)
        o[i] = .5 * b[i] + .25 * (i > 0 ? b[i - 1] : b[i]) + .25 * (i + 1 < b.size() ? b[i + 1] : b[i]);
    return o;
}
bool has (const juce::var& d)
{
    if (auto* st = js::get (d, "steps").getArray())
        for (auto& v : *st)
            if (js::toNumber (v) != 0)
                return true;
    return js::get (d, "notes").size() > 0;
}
bool plays (const juce::var& S, const juce::var& c)
{
    if (auto* pats = js::get (S, "patterns").getArray())
        for (auto& p : *pats)
            if (has (js::get (js::get (p, "data"), js::get (c, "id").toString())))
                return true;
    return false;
}
// A.renderPart: the channel on its own (no sends), its part (current pattern, else the first with it,
// up to 4 bars) or one hit; mono at 22.05 kHz
std::vector<float> renderPart (const juce::var& S0, const juce::var& ch, bool hit, const std::atomic<bool>* stop)
{
    auto S = js::deepCopy (S0);
    const auto id = js::get (ch, "id").toString();
    juce::var data;
    double plen = 16;
    if (! hit)
    {
        const auto cur = model::curPat (S);
        if (has (js::get (js::get (cur, "data"), id)))
        {
            data = js::get (js::get (cur, "data"), id);
            plen = js::toNumber (cur, "len");
        }
        else if (auto* pats = js::get (S, "patterns").getArray())
            for (auto& p : *pats)
                if (has (js::get (js::get (p, "data"), id)))
                {
                    data = js::get (js::get (p, "data"), id);
                    plen = js::toNumber (p, "len");
                    break;
                }
        if (! js::truthy (data))
            return {};
    }
    auto p = model::mkPat ("part", hit ? 16 : std::min (64.0, plen));
    auto cell = model::cell (p, id);
    if (hit)
        js::get (cell, "steps").getArray()->set (0, 1);
    else
    {
        js::set (cell, "steps", js::deepCopy (js::get (data, "steps")));
        js::set (cell, "notes", js::deepCopy (js::get (data, "notes")));
    }
    juce::Array<juce::var> pats { p };
    js::set (S, "patterns", pats);
    js::set (S, "cur", js::get (p, "id"));
    js::set (S, "swing", 0);
    js::set (js::get (S, "asc"), "on", false);
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
        {
            const bool me = js::get (c, "id").toString() == id;
            js::set (c, "mute", ! me);
            js::set (c, "solo", false);
            js::set (c, "duck", juce::var());
            if (me)
            {
                js::set (c, "rev", 0);
                js::set (c, "dly", 0);
            }
        }
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.sampleRate = 22050;
    o.tail = false;
    o.stop = stop;
    auto r = engine::renderSong (S, o);
    std::vector<float> x (r.left.size());
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (r.left[i] + r.right[i]) * .5f;
    if (hit) // the hit's .9 s
        x.resize (std::min (x.size(), static_cast<size_t> (.92 * 22050)));
    return x;
}
struct Kick { juce::String name; double punch, tail, f0, rms; int split; std::vector<double> bands; };
std::optional<Kick> listenKick (const juce::var& S, const juce::var& k, const std::atomic<bool>* stop)
{
    const auto x = renderPart (S, k, true, stop);
    if (x.empty())
        return std::nullopt;
    const double sr = 22050;
    const int fr = static_cast<int> (std::lround (sr * .005));
    std::vector<double> env;
    for (size_t s = 0; s + static_cast<size_t> (fr) <= x.size(); s += static_cast<size_t> (fr))
    {
        double e = 0;
        for (size_t i = s; i < s + static_cast<size_t> (fr); ++i)
            e += x[i] * x[i];
        env.push_back (std::sqrt (e / fr));
    }
    double pk = 0;
    size_t pi = 0;
    for (size_t i = 0; i < env.size(); ++i)
        if (env[i] > pk)
        {
            pk = env[i];
            pi = i;
        }
    if (pk < 1e-5)
        return std::nullopt;
    size_t a6 = pi;
    while (a6 < env.size() && env[a6] > pk * .5)
        ++a6;
    size_t a30 = a6;
    while (a30 < env.size() && env[a30] > pk * .0316)
        ++a30;
    // the body: the strongest low frequency once the click and pitch sweep are over
    constexpr int N = 4096;
    std::vector<float> buf (2 * N, 0.0f);
    const auto s0 = static_cast<size_t> (std::lround (sr * .025)), s1 = std::min (x.size(), static_cast<size_t> (std::lround (sr * .25)));
    const size_t wn = s1 > s0 ? s1 - s0 : 1;
    for (size_t i = 0; i < std::min<size_t> (N, wn); ++i)
        buf[i] = x[s0 + i] * static_cast<float> (.5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * static_cast<double> (i) / static_cast<double> (wn)));
    juce::dsp::FFT fft (12);
    fft.performRealOnlyForwardTransform (buf.data(), true);
    double f0 = 55, best = 0;
    for (int i = static_cast<int> (std::ceil (30 / sr * N)); i <= static_cast<int> (std::floor (200 / sr * N)); ++i)
    {
        const double v = static_cast<double> (buf[static_cast<size_t> (2 * i)]) * buf[static_cast<size_t> (2 * i)]
                       + static_cast<double> (buf[static_cast<size_t> (2 * i + 1)]) * buf[static_cast<size_t> (2 * i + 1)];
        if (v > best)
        {
            best = v;
            f0 = i * sr / N;
        }
    }
    double e = 0;
    int n = 0;
    for (auto i = static_cast<size_t> (std::lround (sr * .01)); i < std::min (x.size(), static_cast<size_t> (std::lround (sr * .16))); ++i, ++n)
        e += x[i] * x[i];
    Kick K;
    K.name = js::get (k, "name").toString();
    K.punch = std::max (.002, a6 * .005 - .01);
    K.tail = std::max (.03, a30 * .005 - .01);
    K.f0 = f0;
    K.split = static_cast<int> (std::clamp (std::round (f0 * 2.2 / 5) * 5, 70.0, 220.0));
    K.rms = std::sqrt (e / std::max (1, n));
    if (auto SK = spec (x, sr))
        K.bands = thirds (*SK);
    return K;
}
struct Feel { double floor, lift, rec; };
Feel feelOf (const juce::String& f)
{
    if (f == "clean")
        return { 0, 0, 0 };
    if (f == "pump")
        return { .7, .4, .85 };
    return { .4, .2, .6 };
}
juce::var kickCurve (const Kick& K, double L, const Feel& F)
{
    const double h = std::clamp (K.punch, .006, .07), r = std::clamp (std::max (K.tail, L * F.rec), h + .03, L * .97), x1 = std::min (.003 / L, .03);
    std::vector<std::array<double, 3>> pts { { 0, 1, 0 }, { x1, 0, 0 }, { std::max (h / L, x1 + .005), 0, -.4 } };
    if (r / L < .93)
        pts.push_back ({ r / L, .97, 0 });
    pts.push_back ({ 1, 1, 0 });
    juce::Array<juce::var> a;
    for (auto& q : pts)
        a.add (juce::Array<juce::var> { std::round (q[0] * 1e4) / 1e4, q[1], q[2] });
    return a;
}
} // namespace

juce::String signature (const juce::var& S)
{
    const auto a = js::get (S, "asc");
    if (! js::truthy (a) || ! js::truthy (js::get (a, "on")) || ! js::truthy (js::get (js::get (a, "ap"), "on")))
        return {};
    juce::String s;
    s << js::get (S, "bpm").toString() << "#" << js::get (a, "src").toString() << "#" << juce::JSON::toString (js::get (a, "trig"), true) << "#" << js::get (a, "band").toString() << "#";
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            s << js::get (c, "id").toString() << ":" << js::get (c, "type").toString() << ":" << juce::String (num (c, "vol", .8), 2) << ":" << (js::truthy (js::get (c, "mute")) ? 1 : 0)
              << ":" << num (c, "tune", 0) << ":" << js::get (js::get (c, "duck"), "src").toString() << ",";
    if (auto* pats = js::get (S, "patterns").getArray())
        for (auto& p : *pats)
            s << js::get (p, "len").toString() << juce::JSON::toString (js::get (p, "data"), true);
    s << "#" << juce::JSON::toString (js::get (js::get (a, "ap"), "locks"), true) << "#" << js::get (js::get (a, "ap"), "feel").toString();
    return juce::String::toHexString (s.hashCode64());
}

AutopilotResult run (juce::var& S, const std::atomic<bool>* stop)
{
    AutopilotResult out;
    model::ascEnsure (S);
    auto a = js::get (S, "asc");
    auto ap = js::get (a, "ap");
    if (! js::truthy (js::get (ap, "on")) || ! js::truthy (js::get (a, "on")))
        return out;
    auto locks = js::get (ap, "locks");
    if (! locks.isObject())
    {
        locks = js::object();
        js::set (ap, "locks", locks);
    }
    if (! js::get (locks, "chans").isObject())
        js::set (locks, "chans", js::object());
    const auto feel = feelOf (js::get (ap, "feel").toString());
    out.ran = true;
    // the kick to listen to
    juce::var kick;
    const auto srcs = model::ascSources (S, a);
    for (auto& c : srcs)
        if (! js::truthy (kick) && plays (S, c))
            kick = c;
    if (! js::truthy (kick) && ! srcs.isEmpty())
        kick = srcs[0];
    if (! js::truthy (kick))
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (! js::truthy (kick) && model::isKick (c) && plays (S, c))
                    kick = c;
    const auto K = js::truthy (kick) ? listenKick (S, kick, stop) : std::nullopt;
    if (K)
    {
        out.kickName = K->name;
        out.punch = K->punch;
        out.tail = K->tail;
        out.f0 = K->f0;
    }
    const double bpm = num (S, "bpm", 120);
    if (! js::truthy (js::get (locks, "shape")) && js::get (a, "src").toString() != "rhythm")
    {
        // the length: the usual gap between the kick's hits in the current pattern
        const auto p = model::curPat (S);
        const int plen = static_cast<int> (num (p, "len", 16));
        std::set<int> hits;
        for (auto& c : srcs)
        {
            const auto d = js::get (js::get (p, "data"), js::get (c, "id").toString());
            if (auto* st = js::get (d, "steps").getArray())
                for (int i = 0; i < st->size() && i < plen; ++i)
                    if (js::toNumber (st->getReference (i)) != 0)
                        hits.insert (i);
            if (auto* ns = js::get (d, "notes").getArray())
                for (auto& n : *ns)
                    if (const int i = static_cast<int> (std::floor (js::toNumber (n, "s"))); i >= 0 && i < plen)
                        hits.insert (i);
        }
        if (! hits.empty())
        {
            std::vector<int> h (hits.begin(), hits.end());
            std::map<int, int> n;
            if (h.size() == 1)
                n[plen] = 1;
            else
                for (size_t i = 0; i < h.size(); ++i)
                    ++n[(i + 1 < h.size() ? h[i + 1] : h[0] + plen) - h[i]];
            int gap = 0, best = -1;
            for (auto& [g, c] : n)
                if (c > best)
                {
                    best = c;
                    gap = g;
                }
            int L = 1;
            for (int v : { 16, 8, 6, 4, 3, 2, 1 })
                if (v <= gap)
                {
                    L = v;
                    break;
                }
            js::set (a, "len", L);
            out.len = L;
        }
        if (K)
        {
            js::set (a, "curve", kickCurve (*K, num (a, "len", 2) * 60 / bpm / 4, feel));
            js::set (a, "shape", "auto");
            js::set (a, "preset", "Autopilot");
            js::set (a, "base", "Autopilot");
            out.curve = true;
        }
    }
    if (! js::truthy (js::get (locks, "xover")) && K)
    {
        js::set (a, "xover", K->split);
        out.split = K->split;
    }
    static const std::map<juce::String, double> smart { { "808s", 1 }, { "Bass", 1 }, { "Pads", .8 }, { "Strings & Brass", .75 }, { "Chords & Stabs", .75 }, { "Keys", .6 },
                                                        { "Plucks", .55 }, { "Mallets & Bells", .5 }, { "Leads", .5 }, { "Vox", .4 }, { "FX", .5 } };
    for (auto& c : model::ascCandidates (S, a))
    {
        if (stop != nullptr && stop->load())
        {
            out.ran = false;
            return out;
        }
        const auto id = js::get (c, "id").toString();
        if (js::truthy (js::get (js::get (locks, "chans"), id)) || js::truthy (js::get (js::get (c, "duck"), "src")))
            continue;
        auto o = js::object();
        js::set (o, "ap", true);
        if (model::isDrum (c))
        {
            js::set (o, "on", false);
            js::set (js::get (a, "chans"), id, o);
            out.why[id] = "Autopilot leaves drums out so the groove keeps its punch. Click it to duck it anyway.";
            continue;
        }
        const auto shape = [&feel] (double d) { return std::round (std::clamp (std::max (feel.floor, d + (1 - d) * feel.lift), .15, 1.0) * 20) / 20; };
        std::optional<Spec> Sp;
        if (plays (S, c))
            Sp = spec (renderPart (S, c, false, stop), 22050);
        double d;
        if (! Sp)
        {
            const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString());
            d = shape (js::get (c, "type").toString() == "vocal" ? .35 : s != nullptr && smart.count (s->cat) != 0 ? smart.at (s->cat) : .5);
            out.why[id] = "Autopilot: set from what kind of sound it is";
        }
        else
        {
            const auto cb = blur (thirds (*Sp));
            const double split = K ? K->split : 120, low = bandE (*Sp, 25, split * 1.15) / std::max (1e-12, bandE (*Sp, 25, 12000));
            double ov = 0;
            if (K && ! K->bands.empty())
            {
                const auto kb = blur (K->bands);
                for (size_t i = 0; i < cb.size(); ++i)
                    ov += std::min (cb[i], kb[i]);
            }
            ov = std::max (ov, std::pow (low, .8)); // energy right under the kick counts in full
            const double rel = K && K->rms > 0 ? Sp->rms / K->rms : .5, lv = std::min (1.0, rel * 1.6);
            d = shape (.18 + .82 * std::sqrt (std::min (1.0, ov)) * (.55 + .45 * lv));
            out.why[id] = "Autopilot: its sound overlaps the kick's by " + juce::String (juce::roundToInt (std::min (1.0, ov) * 100)) + "%, and it's "
                        + (rel >= 1.95 ? juce::String ("over twice as loud as") : juce::String (juce::roundToInt (rel * 100)) + "% as loud as") + " the kick";
        }
        js::set (o, "on", true);
        js::set (o, "depth", d);
        js::set (js::get (a, "chans"), id, o);
        ++out.depths;
    }
    if (stop != nullptr && stop->load())
        out.ran = false;
    return out;
}

void apply (juce::var& S, const juce::var& heard, const AutopilotResult& r)
{
    if (! r.ran)
        return;
    model::ascEnsure (S);
    const auto a = js::get (S, "asc"), h = js::get (heard, "asc");
    const auto take = [&] (const char* k) { js::set (a, k, js::deepCopy (js::get (h, k))); };
    if (r.len > 0)
        take ("len");
    if (r.curve)
        for (auto* k : { "curve", "shape", "preset", "base" })
            take (k);
    if (r.split > 0)
        take ("xover");
    for (auto& [id, why] : r.why)
        js::set (js::get (a, "chans"), id, js::deepCopy (js::get (js::get (h, "chans"), id)));
}

juce::String songDepth (juce::var& S, bool& ok)
{
    ok = false;
    const auto a = model::ascOf (S);
    const int bars = std::max (1, static_cast<int> (std::ceil (model::songLen (S) / 16)));
    std::set<juce::String> tg, src;
    for (auto& c : model::ascTargets (S, a))
        tg.insert (js::get (c, "id").toString());
    for (auto& c : model::ascSources (S, a))
        src.insert (js::get (c, "id").toString());
    auto* clips = js::get (S, "clips").getArray();
    bool any = false;
    for (auto& k : *clips)
        any = any || model::clipOk (S, k);
    if (! any)
        return "Put some patterns in the playlist first, then it can follow the song.";
    std::vector<int> busy (static_cast<size_t> (bars), 0);
    std::vector<bool> kick (static_cast<size_t> (bars), false);
    const auto tracks = js::get (S, "tracks");
    for (int b = 0; b < bars; ++b)
    {
        std::set<juce::String> seen;
        const double b0 = b * 16, b1 = b0 + 16;
        for (auto& k : *clips)
        {
            const int t = static_cast<int> (js::toNumber (k, "t"));
            if (! model::clipOk (S, k) || (t < tracks.size() && js::truthy (js::get (tracks[t], "mute"))))
                continue;
            const double s0 = js::toNumber (k, "s"), s1 = s0 + model::clipLen (S, k);
            if (s1 <= b0 || s0 >= b1 || js::truthy (js::get (k, "a")))
                continue;
            const auto p = model::pat (S, js::get (k, "p"));
            if (! js::truthy (p))
                continue;
            const double plen = js::toNumber (p, "len");
            if (auto* data = js::get (p, "data").getDynamicObject())
                for (auto& prop : data->getProperties())
                {
                    const auto id = prop.name.toString();
                    const auto ch = model::chan (S, id);
                    if (! js::truthy (ch) || js::truthy (js::get (ch, "mute")) || (tg.count (id) == 0 && src.count (id) == 0))
                        continue;
                    for (double st = std::max (b0, std::floor (s0)); st < std::min (b1, s1); ++st)
                    {
                        const double l = std::fmod (std::fmod (st - s0 + num (k, "off", 0), plen) + plen, plen);
                        bool sound = false;
                        if (auto* steps = js::get (prop.value, "steps").getArray(); steps != nullptr && static_cast<int> (l) < steps->size())
                            sound = js::toNumber (steps->getReference (static_cast<int> (l))) != 0;
                        if (auto* ns = js::get (prop.value, "notes").getArray())
                            for (auto& n : *ns)
                                sound = sound || (js::toNumber (n, "s") < l + 1 && js::toNumber (n, "s") + js::toNumber (n, "l") > l);
                        if (sound)
                        {
                            if (tg.count (id) != 0)
                                seen.insert (id);
                            if (src.count (id) != 0)
                                kick[static_cast<size_t> (b)] = true;
                            break;
                        }
                    }
                }
        }
        busy[static_cast<size_t> (b)] = static_cast<int> (seen.size());
    }
    const int top = *std::max_element (busy.begin(), busy.end());
    if (top == 0)
        return "Nothing in the song ducks yet.";
    const double amt = num (a, "amt", .6);
    std::vector<double> val;
    for (auto n : busy)
        val.push_back (std::round (amt * (.4 + .6 * n / top) * 20) / 20);
    for (int b = 1; b < bars; ++b)
        if (! kick[static_cast<size_t> (b)])
            val[static_cast<size_t> (b)] = val[static_cast<size_t> (b - 1)];
    for (int b = bars - 1; b >= 0; --b)
        if (! kick[static_cast<size_t> (b)] && b < bars - 1 && std::none_of (kick.begin(), kick.begin() + b, [] (bool x) { return x; }))
            val[static_cast<size_t> (b)] = val[static_cast<size_t> (b + 1)];
    juce::Array<juce::var> pts;
    const auto pt = [&pts] (double s, double v) { auto o = js::object(); js::set (o, "s", s); js::set (o, "v", v); pts.add (o); };
    pt (0, val[0]);
    for (int b = 1; b < bars; ++b)
        if (val[static_cast<size_t> (b)] != val[static_cast<size_t> (b - 1)])
        {
            pt (b * 16 - 1, val[static_cast<size_t> (b - 1)]);
            pt (b * 16, val[static_cast<size_t> (b)]);
        }
    pt (bars * 16, val.back());
    if (! js::get (S, "autos").isArray())
        js::set (S, "autos", juce::Array<juce::var>());
    juce::var lane;
    for (auto& x : *js::get (S, "autos").getArray())
        if (js::get (x, "ch").toString() == "g" && js::get (x, "k").toString() == "ascamt")
            lane = x;
    if (js::truthy (lane))
        js::set (lane, "pts", pts);
    else
    {
        lane = js::object();
        js::set (lane, "id", juce::Uuid().toString().substring (0, 8));
        js::set (lane, "ch", "g");
        js::set (lane, "k", "ascamt");
        js::set (lane, "pts", pts);
        js::get (S, "autos").getArray()->add (lane);
    }
    ok = true;
    const double lo = *std::min_element (val.begin(), val.end()), hi = *std::max_element (val.begin(), val.end());
    return "Sidechain depth now follows the song: " + juce::String (juce::roundToInt (lo * 100)) + "% where it's sparse, up to " + juce::String (juce::roundToInt (hi * 100))
         + "% where it's busy. Edit the lane in the playlist.";
}
} // namespace bb::sidechain
