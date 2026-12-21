#include "model/Sidechain.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <cmath>
#include <regex>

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

juce::var& ascEnsure (juce::var& S)
{
    auto a = js::get (S, "asc");
    if (js::truthy (a) && js::toNumber (a, "_v") == 2)
        return S;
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
    return S;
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
    const auto o = js::get (js::get (a, "chans"), js::get (c, "id").toString());
    if (o.isObject() && ! js::isNullish (js::get (o, "on")))
        return js::truthy (js::get (o, "on"));
    return ! isDrum (c);
}

double ascDepth (const juce::var& a, const juce::var& c)
{
    const auto o = js::get (js::get (a, "chans"), js::get (c, "id").toString());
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
} // namespace bb::model
