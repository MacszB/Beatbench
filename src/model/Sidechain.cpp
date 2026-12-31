#include "model/Sidechain.h"
#include "model/PatternMix.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <cmath>
#include <regex>
#include <set>

namespace bb::model
{
namespace
{
juce::var shapeVar (const CurvePoints& p)
{
    juce::Array<juce::var> a;
    for (auto& [x, y, t] : p)
        a.add (juce::Array<juce::var> { x, y, t });
    return a;
}
juce::var steps16 (std::initializer_list<int> v)
{
    juce::Array<juce::var> a;
    for (auto x : v)
        a.add (x);
    return a;
}
} // namespace

const std::map<juce::String, CurvePoints>& ascShapes()
{
    static const std::map<juce::String, CurvePoints> s {
        { "pump", { { 0, 1, 0 }, { .012, 0, 0 }, { .06, 0, -.45 }, { 1, 1, 0 } } },
        { "smooth", { { 0, 1, 0 }, { .03, .08, -.25 }, { .85, 1, 0 }, { 1, 1, 0 } } },
        { "hard", { { 0, 1, 0 }, { .006, 0, 0 }, { .45, 0, 0 }, { .5, 1, 0 }, { 1, 1, 0 } } },
        { "gentle", { { 0, 1, 0 }, { .1, .3, -.5 }, { 1, 1, 0 } } },
        { "bounce", { { 0, 1, 0 }, { .01, 0, 0 }, { .28, 1, -.3 }, { .4, .35, .3 }, { .68, 1, -.3 }, { 1, 1, 0 } } },
        { "swell", { { 0, 0, .55 }, { 1, 1, 0 } } },
        { "gate", { { 0, 1, 0 }, { .5, 1, 0 }, { .52, 0, 0 }, { .97, 0, 0 }, { 1, 1, 0 } } },
        { "ramp", { { 0, 1, 0 }, { .01, 0, 0 }, { 1, 1, 0 } } } };
    return s;
}

juce::var ascEnsure (juce::var& S)
{
    auto a = js::get (S, "asc");
    if (js::truthy (a) && js::toNumber (a, "_v") == 2)
        return a;
    // ASC0, then what the project has
    auto d = js::object();
    js::set (d, "on", false);
    js::set (d, "src", "auto");
    js::set (d, "trig", juce::Array<juce::var>());
    js::set (d, "steps", steps16 ({ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }));
    js::set (d, "amt", .6);
    js::set (d, "len", 2);
    js::set (d, "curve", juce::var());
    js::set (d, "shape", "pump");
    js::set (d, "preset", "Classic duck");
    js::set (d, "base", "Classic duck");
    js::set (d, "vel", false);
    js::set (d, "off", 0);
    js::set (d, "band", "full");
    js::set (d, "xover", 180);
    js::set (d, "chans", js::object());
    auto ap = js::object();
    js::set (ap, "on", true);
    auto locks = js::object();
    js::set (locks, "chans", js::object());
    js::set (ap, "locks", locks);
    js::set (d, "ap", ap);
    if (js::truthy (a))
        js::spreadInto (d, a);
    a = d;
    js::set (S, "asc", a);
    // older projects: a named shape with a release time, 'beat' or 'half' triggers, a list of left-out channels
    const auto curve = js::get (a, "curve");
    if (! curve.isArray() || curve.size() < 2)
    {
        const auto shape = js::get (a, "shape").toString();
        js::set (a, "curve", shapeVar (ascShapes().count (shape) != 0 ? ascShapes().at (shape) : ascShapes().at ("pump")));
        if (const auto rel = js::get (a, "rel"); ! js::isNullish (rel))
        {
            const double r = js::toNumber (rel);
            js::set (a, "len", r <= .1 ? 1 : r <= .26 ? 2 : r <= .45 ? 4 : 8);
        }
    }
    const auto src = js::get (a, "src").toString();
    if (src == "beat" || src == "half")
    {
        const int n = src == "beat" ? 4 : 2;
        juce::Array<juce::var> st;
        for (int i = 0; i < 16; ++i)
            st.add (i % n != 0 ? 0 : 1);
        js::set (a, "steps", st);
        js::set (a, "src", "rhythm");
    }
    else if (src != "auto" && src != "chans" && src != "rhythm")
    {
        juce::Array<juce::var> trig;
        if (src.isNotEmpty())
            trig.add (src);
        js::set (a, "trig", trig);
        js::set (a, "src", src.isNotEmpty() ? "chans" : "auto");
    }
    if (! js::get (a, "chans").isObject())
        js::set (a, "chans", js::object());
    if (auto* ex = js::get (a, "ex").getArray())
    {
        for (auto& id : *ex)
        {
            auto c = js::get (js::get (a, "chans"), id.toString());
            if (! c.isObject())
                c = js::object();
            js::set (c, "on", false);
            js::set (js::get (a, "chans"), id.toString(), c);
        }
        js::remove (a, "ex");
    }
    if (! js::get (a, "steps").isArray() || js::get (a, "steps").size() != 16)
        js::set (a, "steps", steps16 ({ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }));
    if (! js::get (a, "trig").isArray())
        js::set (a, "trig", juce::Array<juce::var>());
    js::remove (a, "rel");
    js::set (a, "_v", 2);
    return a;
}

juce::var ascOf (const juce::var& S)
{
    auto copy = js::object();
    js::set (copy, "asc", js::deepCopy (js::get (S, "asc")));
    ascEnsure (copy);
    return js::get (copy, "asc");
}

CurvePoints curvePoints (const juce::var& curve)
{
    CurvePoints p;
    if (auto* a = curve.getArray())
        for (auto& pt : *a)
            p.push_back ({ js::toNumber (pt[0]), js::toNumber (pt[1]), pt.size() > 2 ? js::toNumber (pt[2]) : 0.0 });
    return p;
}

double ascBend (double u, double t)
{
    if (t == 0 || std::isnan (t))
        return u;
    return t > 0 ? std::pow (u, 1 + 3 * t) : 1 - std::pow (1 - u, 1 - 3 * t);
}

double ascCurve (const CurvePoints& pts, double x)
{
    if (pts.empty())
        return 1;
    if (x <= pts[0][0])
        return pts[0][1];
    for (size_t i = 0; i + 1 < pts.size(); ++i)
    {
        const auto& [x0, y0, t] = pts[i];
        const double x1 = pts[i + 1][0], y1 = pts[i + 1][1];
        if (x <= x1)
            return x1 - x0 < 1e-9 ? y1 : y0 + (y1 - y0) * ascBend ((x - x0) / (x1 - x0), t);
    }
    return pts.back()[1];
}

bool isDrum (const juce::var& c, const SoundCatalog& sounds)
{
    static const juce::StringArray drums { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Cymbals", "Toms", "Percussion" };
    const auto* s = sounds.find (js::get (c, "type").toString());
    return js::get (c, "type").toString() != "vocal" && s != nullptr && drums.contains (s->cat);
}

bool isKick (const juce::var& c, const SoundCatalog& sounds)
{
    if (js::get (c, "type").toString() == "vocal")
        return false;
    const auto* s = sounds.find (js::get (c, "type").toString());
    if (s != nullptr && s->cat == "Kicks")
        return true;
    static const std::regex re (R"(\b(kick|kik|bd|bass ?drum)\b)", std::regex::ECMAScript | std::regex::icase);
    return std::regex_search (js::get (c, "name").toString().toStdString(), re);
}

juce::Array<juce::var> ascSources (const juce::var& S, const juce::var& a)
{
    juce::Array<juce::var> out;
    const auto src = js::get (a, "src").toString();
    if (src == "rhythm")
        return out;
    if (src == "chans")
    {
        if (auto* t = js::get (a, "trig").getArray())
            for (auto& id : *t)
                if (const auto c = chan (S, id); js::truthy (c))
                    out.add (c);
        return out;
    }
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (isKick (c))
                out.add (c);
    return out;
}

std::optional<std::vector<double>> ascRhythm (const juce::var& S, const juce::var& a)
{
    const auto src = js::get (a, "src").toString();
    if (src == "rhythm")
    {
        std::vector<double> r;
        for (int i = 0; i < 16; ++i)
            r.push_back (js::toNumber (js::get (a, "steps")[i]));
        return r;
    }
    if (src == "auto" && ascSources (S, a).isEmpty())
        return std::vector<double> { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
    return std::nullopt;
}

juce::Array<juce::var> ascCandidates (const juce::var& S, const juce::var& a)
{
    juce::StringArray src;
    for (auto& c : ascSources (S, a))
        src.add (js::get (c, "id").toString());
    juce::Array<juce::var> out;
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (! src.contains (js::get (c, "id").toString()))
                out.add (c);
    return out;
}

bool ascIn (const juce::var& a, const juce::var& c)
{
    const auto o = js::get (js::get (a, "chans"), channelOfStrip (js::get (c, "id").toString()));
    if (o.isObject() && ! js::isNullish (js::get (o, "on")))
        return js::truthy (js::get (o, "on"));
    return ! isDrum (c);
}

double ascDepth (const juce::var& a, const juce::var& c)
{
    const auto o = js::get (js::get (a, "chans"), channelOfStrip (js::get (c, "id").toString()));
    if (o.isObject() && ! js::isNullish (js::get (o, "depth")))
        return js::toNumber (js::get (o, "depth"));
    return 1;
}

juce::Array<juce::var> ascTargets (const juce::var& S, const juce::var& a)
{
    juce::Array<juce::var> out;
    for (auto& c : ascCandidates (S, a))
        if (ascIn (a, c) && ! js::truthy (js::get (js::get (c, "duck"), "src")))
            out.add (c);
    return out;
}

namespace
{
juce::var shapeVar (const juce::String& name)
{
    const auto& m = ascShapes();
    const auto& p = m.count (name) != 0 ? m.at (name) : m.at ("pump");
    juce::Array<juce::var> a;
    for (auto& [x, y, t] : p)
        a.add (juce::Array<juce::var> { x, y, t });
    return a;
}
juce::var rhythmVar (const juce::String& r)
{
    juce::Array<juce::var> a;
    for (auto c : r)
        a.add (c == 'x' || c == 'X' ? 1.0 : c == 'o' || c == 'O' ? .5 : 0.0);
    return a;
}
} // namespace

const juce::Array<juce::var>& ascPresets()
{
    // sidechain.js PRESETS (rhythm: x a dip, o a soft one)
    struct P { const char* name; const char* shape; double len, amt; const char* band; double xover; const char* rhythm; };
    static const juce::Array<juce::var> list = []
    {
        const P ps[] { { "Classic duck", "pump", 2, .6, "full", 0, "" }, { "Big pump", "pump", 4, .85, "full", 0, "" }, { "Subtle glue", "smooth", 2, .3, "full", 0, "" },
                       { "Gentle wave", "gentle", 4, .6, "full", 0, "" }, { "Hard chop", "hard", 2, 1, "full", 0, "" }, { "Clean low end", "pump", 2, 1, "low", 160, "" },
                       { "808 room", "gentle", 1, .85, "low", 120, "" }, { "Bouncy", "bounce", 4, .75, "full", 0, "" }, { "Breathing", "swell", 4, .7, "full", 0, "" },
                       { "Airy pulse", "pump", 2, .8, "high", 1800, "" }, { "Offbeat pump", "pump", 4, .85, "full", 0, "--x---x---x---x-" },
                       { "Half-time", "pump", 8, .8, "full", 0, "x-------x-------" }, { "Trance gate", "gate", 1, 1, "full", 0, "xxxxxxxxxxxxxxxx" },
                       { "Trance gate (accents)", "gate", 1, 1, "full", 0, "xoxoxoxoxoxoxoxo" }, { "Stutter", "ramp", 1, .9, "full", 0, "xx-xx-x-xx-xx-x-" } };
        juce::Array<juce::var> out;
        for (auto& p : ps)
        {
            auto o = js::object();
            js::set (o, "name", p.name);
            js::set (o, "curve", shapeVar (p.shape));
            js::set (o, "shape", p.shape);
            js::set (o, "len", p.len);
            js::set (o, "amt", p.amt);
            js::set (o, "band", p.band);
            if (p.xover > 0)
                js::set (o, "xover", p.xover);
            if (juce::String (p.rhythm).isNotEmpty())
                js::set (o, "rhythm", rhythmVar (p.rhythm));
            out.add (o);
        }
        return out;
    }();
    return list;
}

void ascApply (juce::var& a, const juce::var& p)
{
    const bool hasCurve = js::get (p, "curve").isArray();
    js::set (a, "curve", hasCurve ? js::deepCopy (js::get (p, "curve")) : shapeVar (js::get (p, "shape").toString()));
    js::set (a, "shape", hasCurve ? juce::var (js::isNullish (js::get (p, "shape")) ? "custom" : js::get (p, "shape")) : js::get (p, "shape"));
    js::set (a, "len", js::truthy (js::get (p, "len")) ? js::get (p, "len") : juce::var (2));
    js::set (a, "amt", js::isNullish (js::get (p, "amt")) ? juce::var (.6) : js::get (p, "amt"));
    js::set (a, "band", js::truthy (js::get (p, "band")) ? js::get (p, "band") : juce::var ("full"));
    if (js::truthy (js::get (p, "xover")))
        js::set (a, "xover", js::get (p, "xover"));
    js::set (a, "vel", js::truthy (js::get (p, "vel")));
    js::set (a, "off", js::truthy (js::get (p, "off")) ? js::get (p, "off") : juce::var (0));
    if (const auto r = js::get (p, "rhythm"); r.isArray() || r.isString())
    {
        js::set (a, "src", "rhythm");
        js::set (a, "steps", r.isArray() ? js::deepCopy (r) : rhythmVar (r.toString()));
    }
    else if (js::get (a, "src").toString() == "rhythm")
        js::set (a, "src", "auto");
    js::set (a, "preset", js::get (p, "name"));
    js::set (a, "base", js::get (p, "name"));
}

void ascOwn (juce::var& a, const juce::String& kind, const juce::String& id)
{
    auto ap = js::get (a, "ap");
    if (! js::truthy (js::get (ap, "on")))
        return;
    auto locks = js::get (ap, "locks");
    if (! locks.isObject())
    {
        locks = js::object();
        js::set (ap, "locks", locks);
    }
    if (kind == "chan")
    {
        if (! js::get (locks, "chans").isObject())
            js::set (locks, "chans", js::object());
        js::set (js::get (locks, "chans"), id, true);
        js::remove (js::get (js::get (a, "chans"), id), "ap");
    }
    else
        js::set (locks, kind, true);
}

juce::String ascSummary (const juce::var& S)
{
    const auto a = ascOf (S);
    const auto tg = ascTargets (S, a);
    const auto src = ascSources (S, a);
    const auto r = ascRhythm (S, a);
    const juce::String s = tg.size() == 1 ? "s" : "";
    juce::StringArray names, srcNames;
    for (auto& c : tg)
        names.add (js::get (c, "name").toString());
    for (auto& c : src)
        srcNames.add (js::get (c, "name").toString());
    const auto who = tg.isEmpty() ? juce::String ("nothing yet") : tg.size() <= 4 ? names.joinIntoString (", ") : juce::String (tg.size()) + " channels";
    const auto how = r ? (js::get (a, "src").toString() == "rhythm" ? "pump" + s + " to the sidechain's own rhythm" : "pump" + s + " on every beat (no kick found)")
                       : ! src.isEmpty() ? "duck" + s + " under " + srcNames.joinIntoString (" and ") : "wait" + s + " for a trigger channel";
    const auto band = js::get (a, "band").toString();
    const auto x = juce::String (juce::roundToInt (js::toNumber (a, "xover")));
    const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
    return who + " " + how + (band == "low" ? dot + "lows only, under " + x + " Hz" : band == "high" ? dot + "highs only, above " + x + " Hz" : juce::String());
}

void ascSmart (const juce::var& S, juce::var& a)
{
    static const std::map<juce::String, double> smart { { "808s", 1 }, { "Bass", 1 }, { "Pads", .8 }, { "Strings & Brass", .75 }, { "Chords & Stabs", .75 },
                                                        { "Keys", .6 }, { "Plucks", .55 }, { "Mallets & Bells", .5 }, { "Leads", .5 }, { "Vox", .4 }, { "FX", .5 } };
    auto chans = js::object();
    for (auto& c : ascCandidates (S, a))
    {
        const auto* s = SoundCatalog::builtIn().find (js::get (c, "type").toString());
        auto o = js::object();
        if (js::get (c, "type").toString() == "vocal")
            js::set (o, "on", true), js::set (o, "depth", .35);
        else if (s != nullptr && smart.count (s->cat) != 0)
            js::set (o, "on", true), js::set (o, "depth", smart.at (s->cat));
        else
            js::set (o, "on", false);
        js::set (chans, js::get (c, "id").toString(), o);
    }
    js::set (a, "chans", chans);
}

int ascFit (const juce::var& S, juce::var& a)
{
    // sidechain.js gaps: between trigger hits, in 16th steps
    std::vector<int> hits;
    int len = 16;
    if (const auto r = ascRhythm (S, a))
    {
        for (int i = 0; i < 16 && i < static_cast<int> (r->size()); ++i)
            if ((*r)[static_cast<size_t> (i)] != 0)
                hits.push_back (i);
    }
    else
    {
        const auto p = curPat (S);
        len = static_cast<int> (js::toNumber (p, "len"));
        std::set<int> set;
        for (auto& c : ascSources (S, a))
        {
            const auto d = js::get (js::get (p, "data"), js::get (c, "id").toString());
            if (auto* st = js::get (d, "steps").getArray())
                for (int i = 0; i < st->size() && i < len; ++i)
                    if (js::toNumber (st->getReference (i)) != 0)
                        set.insert (i);
            if (auto* ns = js::get (d, "notes").getArray())
                for (auto& n : *ns)
                    if (const int i = static_cast<int> (std::floor (js::toNumber (n, "s"))); i >= 0 && i < len)
                        set.insert (i);
        }
        hits.assign (set.begin(), set.end());
    }
    if (hits.empty())
        return 0;
    std::map<int, int> n;
    if (hits.size() == 1)
        n[len] = 1;
    else
        for (size_t i = 0; i < hits.size(); ++i)
            ++n[(i + 1 < hits.size() ? hits[i + 1] : hits[0] + len) - hits[i]];
    // the most common gap (the smaller one on a tie)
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
    return L;
}
} // namespace bb::model
