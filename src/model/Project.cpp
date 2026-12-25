#include "model/Project.h"

#include "model/JsValue.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <limits>

namespace bb::model
{
namespace
{
using js::get;
using js::has;
using js::set;
using js::setIfNullish;
using js::toNumber;
using js::truthy;

using Props = std::initializer_list<std::pair<const char*, juce::var>>;

juce::var obj (Props props)
{
    auto o = js::object();
    for (auto& [k, v] : props)
        set (o, k, v);
    return o;
}

juce::var zeros (int n)
{
    juce::Array<juce::var> a;
    for (int i = 0; i < n; ++i)
        a.add (0.0);
    return a;
}

juce::var eq0() { return zeros (3); }

// {...a, ...b}
juce::var spread (const juce::var& a, const juce::var& b, const juce::var& c = juce::var::undefined())
{
    auto o = js::object();
    js::spreadInto (o, a);
    js::spreadInto (o, b);
    js::spreadInto (o, c);
    return o;
}

// Array.prototype.sort with a numeric comparator (a - b): stable, NaN counts as equal.
template <typename Key>
void sortBy (juce::Array<juce::var>& items, Key key)
{
    std::vector<juce::var> v (items.begin(), items.end());
    std::stable_sort (v.begin(), v.end(), [&] (const juce::var& x, const juce::var& y) { return key (x) - key (y) < 0; });
    items.clearQuick();
    for (auto& x : v)
        items.add (x);
}

const SoundInfo& soundOrLead (const juce::String& type, const SoundCatalog& sounds)
{
    if (auto* s = sounds.find (type))
        return *s;
    auto* lead = sounds.find ("lead");
    jassert (lead != nullptr);
    return *lead;
}
} // namespace

juce::String nid()
{
    static const char* digits = "0123456789abcdefghijklmnopqrstuvwxyz";
    thread_local juce::Random random;
    juce::String id;
    for (int i = 0; i < 8; ++i)
        id += juce::String::charToString (static_cast<juce::juce_wchar> (digits[random.nextInt (36)]));
    return id;
}

void renameToSound (juce::var& ch, const juce::String& sound)
{
    if (sound.isNotEmpty() && ! js::truthy (js::get (ch, "ownName")))
        js::set (ch, "name", sound.substring (0, 40));
}

juce::var mkCh (const juce::String& type, const juce::var& overrides, const SoundCatalog& sounds)
{
    const auto& s = soundOrLead (type, sounds);
    auto c = obj ({ { "id", nid() }, { "type", type }, { "name", s.name }, { "color", s.color },
                    { "vol", .8 }, { "pan", 0.0 }, { "rev", s.kind == "synth" ? .2 : .05 }, { "dly", 0.0 },
                    { "tone", .6 }, { "drv", 0.0 }, { "wid", 0.0 }, { "tune", 0.0 }, { "att", 0.0 }, { "rel", 1.0 / 3.0 },
                    { "duck", juce::var() }, { "mute", false }, { "solo", false }, { "eq", eq0() } });
    js::spreadInto (c, js::deepCopy (s.def));
    js::spreadInto (c, overrides);
    return c;
}

juce::var mkPat (const juce::String& name, double len)
{
    return obj ({ { "id", nid() }, { "name", name }, { "len", len }, { "data", js::object() },
                  { "groove", obj ({ { "type", "none" }, { "amt", .5 } }) } });
}

juce::var cell (const juce::var& pattern, const juce::String& channelId)
{
    auto data = get (pattern, "data");
    auto c = get (data, channelId);
    if (! truthy (c))
    {
        c = obj ({ { "steps", juce::var (juce::Array<juce::var>()) }, { "notes", juce::var (juce::Array<juce::var>()) } });
        set (data, channelId, c);
    }
    if (auto* steps = get (c, "steps").getArray())
    {
        const double len = toNumber (pattern, "len");
        while (steps->size() < len)
            steps->add (0.0);
        if (steps->size() > len && len >= 0)
            steps->resize (static_cast<int> (len));
    }
    return c;
}

juce::var vox0()
{
    return obj ({
        { "tune", obj ({ { "on", true }, { "key", "auto" }, { "scale", "auto" }, { "notes", juce::var() }, { "speed", .045 }, { "amt", 1.0 },
                         { "human", .3 }, { "flex", 0.0 }, { "natvib", .6 } }) },
        { "fx", obj ({ { "pitch", 0.0 }, { "formant", 0.0 }, { "octave", 0.0 }, { "octup", 0.0 }, { "robot", 0.0 }, { "vocoder", 0.0 },
                       { "whisper", 0.0 }, { "growl", 0.0 }, { "crush", 0.0 }, { "radio", 0.0 }, { "alien", 0.0 }, { "vib", 0.0 },
                       { "vibRate", 5.5 }, { "double", 0.0 }, { "comp", .45 }, { "deess", .3 }, { "air", .2 }, { "tone", 0.0 } }) },
        { "harm", obj ({ { "a", "off" }, { "b", "off" }, { "level", .55 }, { "width", .7 }, { "loose", .35 } }) },
        { "clean", obj ({ { "on", true }, { "amt", .6 }, { "sens", .5 }, { "gate", .2 }, { "breath", 0.0 }, { "low", 75.0 }, { "hum", "auto" } }) },
        { "preset", "Soft tune" },
    });
}

juce::var voxFill (const juce::var& v)
{
    const auto O = vox0();
    const bool old = truthy (v) && ! truthy (get (v, "clean"));
    juce::var L = js::object();
    if (old)
    {
        const auto tune = get (v, "tune");
        const bool slow = truthy (tune) && toNumber (tune, "speed") < .003;
        L = obj ({ { "tune", obj ({ { "flex", 0.0 }, { "natvib", slow ? 0.0 : .6 } }) },
                   { "fx", obj ({ { "deess", 0.0 }, { "air", 0.0 } }) },
                   { "clean", obj ({ { "on", false } }) } });
    }
    const auto from = [&] (const char* k) { return truthy (v) ? get (v, k) : juce::var::undefined(); };
    auto r = obj ({ { "tune", spread (get (O, "tune"), get (L, "tune"), from ("tune")) },
                    { "fx", spread (get (O, "fx"), get (L, "fx"), from ("fx")) },
                    { "harm", spread (get (O, "harm"), from ("harm")) },
                    { "clean", spread (get (O, "clean"), get (L, "clean"), from ("clean")) },
                    { "preset", truthy (v) && truthy (get (v, "preset")) ? get (v, "preset") : get (O, "preset") } });
    if (truthy (v) && has (v, "track"))
        set (r, "track", get (v, "track")); // undefined (absent) stays out of the JSON
    return r;
}

static juce::var mkVocal0 (const juce::String& name);

juce::var mkVocal (const juce::String& name)
{
    auto c = mkVocal0 (name);
    // a new track's voice changer starts off (no preset that changes the voice yet); older projects have no
    // switch, which counts as on, so their voices stay as they were
    js::set (js::get (js::get (c, "vox"), "fx"), "on", false);
    return c;
}

static juce::var mkVocal0 (const juce::String& name)
{
    return obj ({ { "id", nid() }, { "type", "vocal" }, { "name", name }, { "color", "#ff8fc8" }, { "vol", .85 }, { "pan", 0.0 },
                  { "rev", .16 }, { "dly", .05 }, { "tone", .6 }, { "drv", 0.0 }, { "wid", 0.0 }, { "tune", 0.0 }, { "att", 0.0 },
                  { "rel", 1.0 / 3.0 }, { "duck", juce::var() }, { "mute", false }, { "solo", false }, { "eq", eq0() }, { "vox", voxFill() } });
}

juce::var smp0()
{
    return obj ({ { "sid", juce::var() }, { "name", "" }, { "s", 0.0 }, { "e", 1.0 }, { "fi", 0.0 }, { "fo", 0.0 }, { "root", 60.0 },
                  { "fine", 0.0 }, { "gain", 0.0 }, { "rev", false }, { "norm", false }, { "cut", false },
                  { "loop", false }, { "la", 0.0 }, { "lb", 1.0 }, { "xf", 0.0 },
                  { "env", obj ({ { "on", false }, { "a", 0.0 }, { "d", .3 }, { "s", 1.0 }, { "r", .15 } }) },
                  { "flt", obj ({ { "type", "off" }, { "cut", 1.0 }, { "res", .15 } }) },
                  { "fit", obj ({ { "beats", 0.0 }, { "mode", "stretch" } }) },
                  { "sl", obj ({ { "on", false }, { "by", "equal" }, { "n", 8.0 }, { "div", 4.0 }, { "sens", .5 },
                                 { "pts", juce::var (juce::Array<juce::var>()) } }) } });
}

juce::var smpFill (const juce::var& v)
{
    const auto O = smp0();
    const auto x = truthy (v) && v.getDynamicObject() != nullptr ? v : js::object();
    // f = (a, lo, hi, d) => Number.isFinite(+a) ? B.clamp(+a, lo, hi) : d
    const auto f = [] (const juce::var& a, double lo, double hi, double d)
    {
        const double n = toNumber (a);
        return std::isfinite (n) ? js::clamp (n, lo, hi) : d;
    };

    auto o = spread (O, x);
    for (auto* k : { "env", "flt", "fit", "sl" })
        set (o, k, spread (get (O, k), get (x, k)));

    const auto num = [&] (const char* k) { return toNumber (get (o, k)); };
    set (o, "s", f (get (o, "s"), 0, .999, 0));
    set (o, "e", f (get (o, "e"), num ("s") + .001, 1, 1));
    set (o, "la", f (get (o, "la"), num ("s"), num ("e"), num ("s")));
    set (o, "lb", f (get (o, "lb"), num ("la"), num ("e"), num ("e")));
    set (o, "root", js::jsRound (f (get (o, "root"), 0, 127, 60)));
    set (o, "fine", f (get (o, "fine"), -100, 100, 0));
    set (o, "gain", f (get (o, "gain"), -36, 24, 0));
    set (o, "fi", f (get (o, "fi"), 0, 30, 0));
    set (o, "fo", f (get (o, "fo"), 0, 30, 0));
    set (o, "xf", f (get (o, "xf"), 0, 2, 0));

    const auto sl = get (o, "sl");
    juce::Array<juce::var> pts;
    int before = 0; // cuts before the part that plays: the slices they end are gone
    if (auto* given = get (sl, "pts").getArray())
        for (auto& t : *given)
        {
            const double n = toNumber (t);
            if (n > num ("s") && n < num ("e"))
                pts.add (n);
            else if (n <= num ("s"))
                ++before;
        }
    sortBy (pts, [] (const juce::var& t) { return static_cast<double> (t); });
    set (sl, "pts", pts);
    juce::Array<juce::var> pitch;
    bool any = false;
    if (auto* given = get (sl, "pitch").getArray())
        for (int i = before; i < given->size() && pitch.size() <= pts.size(); ++i)
        {
            pitch.add (f ((*given)[i], -24, 24, 0));
            any = any || std::abs (static_cast<double> (pitch.getLast())) > 0;
        }
    // (Beatbench Native) pitch: semitones per slice; keep: false when a pitched slice plays faster or slower.
    // Both are there only when used, so other projects stay as the web app writes them
    if (any)
        set (sl, "pitch", pitch);
    else
        js::remove (sl, "pitch");
    if (slicesKeepLength (sl))
        js::remove (sl, "keep");
    return o;
}

bool slicesKeepLength (const juce::var& sl)
{
    const auto k = get (sl, "keep");
    return js::isNullish (k) || truthy (k);
}

juce::var applyGroove (juce::var& S, const SoundCatalog::Groove& g, bool setTempo, const SoundCatalog& sounds)
{
    auto p = mkPat (g.name);
    js::get (S, "patterns").getArray()->add (p);
    for (const auto& [type, str] : g.parts)
    {
        // B.chFor: the first channel playing this sound, or a new one
        juce::var ch;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "type").toString() == type)
                {
                    ch = c;
                    break;
                }
        if (! truthy (ch))
        {
            ch = mkCh (type, {}, sounds);
            js::get (S, "channels").getArray()->add (ch);
        }
        auto c = cell (p, js::get (ch, "id").toString());
        auto* steps = js::get (c, "steps").getArray();
        for (int i = 0; i < str.length() && i < static_cast<int> (js::toNumber (p, "len")) && steps != nullptr && i < steps->size(); ++i)
            steps->set (i, str[i] == 'x' ? 1 : 0);
    }
    js::set (S, "cur", js::get (p, "id"));
    if (setTempo)
    {
        js::set (S, "bpm", g.bpm);
        js::set (S, "swing", g.swing);
    }
    return p;
}

juce::var mkSampler (const juce::var& sid, const juce::String& name, const juce::var& overrides)
{
    const auto shortName = name.substring (0, 40);
    auto c = obj ({ { "id", nid() }, { "type", "sampler" }, { "name", shortName.isNotEmpty() ? shortName : juce::String ("Sampler") },
                    { "color", "#f2b84b" }, { "vol", .8 }, { "pan", 0.0 }, { "rev", .06 }, { "dly", 0.0 }, { "tone", .6 }, { "drv", 0.0 },
                    { "wid", 0.0 }, { "tune", 0.0 }, { "att", 0.0 }, { "rel", 1.0 / 3.0 }, { "duck", juce::var() }, { "mute", false },
                    { "solo", false }, { "eq", eq0() },
                    { "smp", smpFill (obj ({ { "sid", sid }, { "name", truthy (sid) ? name : juce::String() } })) } });
    js::spreadInto (c, overrides);
    return c;
}

juce::var mkAudio (const juce::String& name)
{
    return obj ({ { "id", nid() }, { "type", "audio" }, { "name", name.substring (0, 40) }, { "color", "#f29b5a" }, { "vol", .8 }, { "pan", 0.0 },
                  { "rev", .06 }, { "dly", 0.0 }, { "tone", .6 }, { "drv", 0.0 }, { "wid", 0.0 }, { "tune", 0.0 }, { "att", 0.0 },
                  { "rel", 1.0 / 3.0 }, { "duck", juce::var() }, { "mute", false }, { "solo", false }, { "eq", eq0() },
                  { "input", "1" }, { "arm", false } });
}

int rootOf (const juce::var& ch, const SoundCatalog& sounds)
{
    if (! truthy (ch))
        return 60;
    const auto type = get (ch, "type").toString();
    if (type == "sampler")
    {
        const auto smp = get (ch, "smp");
        return truthy (smp) ? static_cast<int> (toNumber (smp, "root")) : 60;
    }
    if (auto* s = sounds.find (type))
        return s->root;
    return 60;
}

bool valid (const juce::var& d)
{
    return truthy (d) && get (d, "channels").isArray() && get (d, "patterns").isArray() && get (d, "patterns").size() > 0
        && get (d, "clips").isArray();
}

juce::var migrate (const juce::var& d, const SoundCatalog& sounds)
{
    if (! valid (d))
        return {};

    set (d, "v", 2.0);
    const double bpm = toNumber (d, "bpm");
    set (d, "bpm", js::clamp (truthy (bpm) ? bpm : 120.0, 40, 240));
    setIfNullish (d, "swing", 0.0);
    setIfNullish (d, "master", .85);
    setIfNullish (d, "mode", "pattern");
    setIfNullish (d, "bars", 32.0);
    setIfNullish (d, "start", 0.0);

    if (const auto tracks = get (d, "tracks"); ! tracks.isArray())
    {
        // Array.from({length: n}): ToLength (NaN and negatives give 0), capped here for sanity
        double n = tracks.isDouble() || tracks.isInt() || tracks.isInt64() ? static_cast<double> (tracks) : 8.0;
        n = std::isnan (n) ? 0.0 : std::clamp (std::floor (n), 0.0, 4096.0);
        juce::Array<juce::var> list;
        for (int i = 0; i < static_cast<int> (n); ++i)
            list.add (obj ({ { "name", "Track " + juce::String (i + 1) }, { "mute", false } }));
        set (d, "tracks", list);
    }

    for (auto& k : *get (d, "clips").getArray())
    {
        if (k.getDynamicObject() == nullptr)
            continue;
        if (js::isNullish (get (k, "s")))
        {
            const auto b = get (k, "b");
            set (k, "s", (truthy (b) ? toNumber (b) : 0.0) * 16);
            js::remove (k, "b");
        }
    }

    for (auto& c : *get (d, "channels").getArray())
    {
        if (c.getDynamicObject() == nullptr)
            continue;
        setIfNullish (c, "dly", 0.0);
        setIfNullish (c, "eq", eq0());
        setIfNullish (c, "tone", .6);
        setIfNullish (c, "rev", .1);
        setIfNullish (c, "pan", 0.0);
        setIfNullish (c, "vol", .8);
        setIfNullish (c, "drv", 0.0);
        setIfNullish (c, "wid", 0.0);
        setIfNullish (c, "tune", 0.0);
        setIfNullish (c, "att", 0.0);
        setIfNullish (c, "rel", 1.0 / 3.0);
        setIfNullish (c, "duck", juce::var());
        const auto type = get (c, "type");
        if (js::looseEquals (type, "vocal"))
            set (c, "vox", voxFill (has (c, "vox") ? get (c, "vox") : juce::var::undefined()));
        else if (js::looseEquals (type, "sampler"))
            set (c, "smp", smpFill (has (c, "smp") ? get (c, "smp") : juce::var::undefined()));
        else if (js::looseEquals (type, "vst3") || js::looseEquals (type, "audio"))
            ; // a plug-in channel or an audio track (the native app's own kinds): kept
        else if (truthy (get (c, "plug")))
            set (c, "type", "vst3"); // (saved after an earlier migrate had made it a Lead: its plug-in says what it is)
        else if (has (c, "input") && has (c, "arm") && (js::looseEquals (type, "lead") || ! sounds.contains (type.toString())))
            set (c, "type", "audio"); // (the same for an audio track: its input and arm say what it is)
        else if (! sounds.contains (has (c, "type") ? type.toString() : juce::String ("undefined")))
            set (c, "type", "lead");
    }

    {
        juce::Array<juce::var> takes;
        if (auto* given = get (d, "takes").getArray())
            for (auto& t : *given)
                if (truthy (t) && truthy (get (t, "id")) && toNumber (t, "dur") > 0)
                    takes.add (t);
        set (d, "takes", takes);
    }

    {
        juce::Array<juce::var> clips;
        for (auto& k : *get (d, "clips").getArray())
            if (truthy (k) && (truthy (get (k, "p")) || truthy (get (k, "a"))))
                clips.add (k);
        set (d, "clips", clips);
    }

    for (auto& p : *get (d, "patterns").getArray())
        if (p.getDynamicObject() != nullptr)
            setIfNullish (p, "groove", obj ({ { "type", "none" }, { "amt", .5 } }));

    {
        juce::Array<juce::var> autos;
        if (auto* given = get (d, "autos").getArray())
            for (auto& a : *given)
                if (truthy (a) && truthy (get (a, "k")) && get (a, "pts").isArray())
                    autos.add (a);
        for (auto& a : autos)
        {
            setIfNullish (a, "id", nid());
            sortBy (*get (a, "pts").getArray(), [] (const juce::var& pt) { return toNumber (get (pt, "s")); });
        }
        set (d, "autos", autos);
    }

    setIfNullish (d, "clip", obj ({ { "mode", "off" }, { "drive", .3 } }));
    setIfNullish (d, "mwid", 1.0);

    for (auto& p : *get (d, "patterns").getArray())
    {
        auto* data = get (p, "data").getDynamicObject();
        if (data == nullptr)
            continue;
        for (auto& entry : data->getProperties())
        {
            const auto& c = entry.value;
            if (c.getDynamicObject() == nullptr)
                continue;
            setIfNullish (c, "steps", juce::Array<juce::var>());
            setIfNullish (c, "notes", juce::Array<juce::var>());
            if (auto* notes = get (c, "notes").getArray())
                for (auto& n : *notes)
                    setIfNullish (n, "v", .8);
        }
    }

    setIfNullish (d, "key", 9.0);
    setIfNullish (d, "scale", "off");

    const auto loop = get (d, "loop");
    if (! (truthy (loop) && toNumber (loop, "b") > toNumber (loop, "a") && toNumber (loop, "a") >= 0))
        set (d, "loop", juce::var());

    const auto& patterns = *get (d, "patterns").getArray();
    const auto cur = get (d, "cur");
    if (std::none_of (patterns.begin(), patterns.end(), [&] (const juce::var& p) { return js::looseEquals (get (p, "id"), cur); }))
        set (d, "cur", get (patterns.getReference (0), "id"));

    js::remove (d, "view");
    return d;
}

juce::var demo (const SoundCatalog& sounds)
{
    const auto k = mkCh ("kick", {}, sounds), c = mkCh ("clap", obj ({ { "vol", .7 } }), sounds),
               h = mkCh ("hat", obj ({ { "vol", .55 }, { "pan", .2 } }), sounds), o = mkCh ("openhat", obj ({ { "vol", .45 }, { "pan", -.2 } }), sounds);
    const auto b = mkCh ("bass", obj ({ { "vol", .75 }, { "tone", .45 } }), sounds), pd = mkCh ("pad", obj ({ { "vol", .6 }, { "rev", .4 } }), sounds),
               l = mkCh ("lead", obj ({ { "vol", .55 }, { "rev", .3 }, { "dly", .25 } }), sounds);
    const auto p1 = mkPat ("Beat"), p2 = mkPat ("Bass line"), p3 = mkPat ("Chords", 32), p4 = mkPat ("Melody");

    const auto id = [] (const juce::var& x) { return get (x, "id").toString(); };
    const auto st = [&] (const juce::var& p, const juce::var& ch, std::initializer_list<int> steps)
    {
        auto x = cell (p, id (ch));
        for (auto i : steps)
            get (x, "steps").getArray()->set (i, 1.0);
    };
    struct Note { double p, s, l, v = .8; };
    const auto N = [] (std::initializer_list<Note> notes)
    {
        juce::Array<juce::var> a;
        for (auto& n : notes)
            a.add (obj ({ { "p", n.p }, { "s", n.s }, { "l", n.l }, { "v", n.v } }));
        return juce::var (a);
    };

    st (p1, k, { 0, 4, 8, 12 });
    st (p1, c, { 4, 12 });
    st (p1, h, { 2, 6, 10, 13 });
    st (p1, o, { 14 });
    set (cell (p2, id (b)), "notes", N ({ { 45, 0, 2, .9 }, { 45, 3, 1, .6 }, { 48, 6, 2, .8 }, { 45, 8, 2, .9 }, { 43, 11, 1, .6 }, { 40, 12, 2, .85 }, { 43, 14, 2, .7 } }));
    set (cell (p3, id (pd)), "notes", N ({ { 57, 0, 8 }, { 60, 0, 8 }, { 64, 0, 8 }, { 53, 8, 8 }, { 57, 8, 8 }, { 60, 8, 8 },
                                           { 55, 16, 8 }, { 60, 16, 8 }, { 64, 16, 8 }, { 55, 24, 8 }, { 59, 24, 8 }, { 62, 24, 8 } }));
    set (cell (p4, id (l)), "notes", N ({ { 76, 0, 2, .9 }, { 74, 2, 1, .7 }, { 72, 3, 3, .8 }, { 69, 6, 2, .75 }, { 72, 8, 2, .8 }, { 74, 10, 2, .85 }, { 76, 12, 4, .9 } }));

    juce::Array<juce::var> clips;
    const auto clip = [] (double t, double s, const juce::var& p) { return obj ({ { "t", t }, { "s", s }, { "p", get (p, "id") } }); };
    for (int i = 0; i < 8; ++i) clips.add (clip (0, i * 16, p1));
    for (int i = 2; i < 8; ++i) clips.add (clip (1, i * 16, p2));
    for (int i : { 4, 6 }) clips.add (clip (2, i * 16, p3));
    for (int i : { 6, 7 }) clips.add (clip (3, i * 16, p4));

    juce::Array<juce::var> tracks;
    for (auto* name : { "Drums", "Bass", "Chords", "Melody", "Track 5", "Track 6", "Track 7", "Track 8" })
        tracks.add (obj ({ { "name", name }, { "mute", false } }));

    return migrate (obj ({ { "bpm", 122.0 }, { "swing", .1 }, { "master", .85 }, { "channels", juce::Array<juce::var> { k, c, h, o, b, pd, l } },
                           { "patterns", juce::Array<juce::var> { p1, p2, p3, p4 } }, { "clips", clips }, { "cur", get (p1, "id") },
                           { "sel", get (k, "id") }, { "mode", "song" }, { "tracks", tracks }, { "bars", 32.0 }, { "start", 0.0 },
                           { "key", 9.0 }, { "scale", "minor" } }),
                    sounds);
}

juce::var blank (double patLen, double newBpm, const SoundCatalog& sounds)
{
    const auto k = mkCh ("kick", {}, sounds), c = mkCh ("clap", obj ({ { "vol", .7 } }), sounds),
               h = mkCh ("hat", obj ({ { "vol", .55 } }), sounds), b = mkCh ("bass", obj ({ { "vol", .75 } }), sounds);
    const auto p = mkPat ("Pattern 1", truthy (patLen) ? patLen : 16);
    return migrate (obj ({ { "bpm", js::clamp (truthy (newBpm) ? newBpm : 120, 40, 240) }, { "swing", 0.0 }, { "master", .85 },
                           { "channels", juce::Array<juce::var> { k, c, h, b } }, { "patterns", juce::Array<juce::var> { p } },
                           { "clips", juce::Array<juce::var>() }, { "cur", get (p, "id") }, { "sel", get (k, "id") }, { "mode", "pattern" },
                           { "tracks", 8.0 }, { "bars", 32.0 }, { "start", 0.0 }, { "key", 0.0 }, { "scale", "off" } }),
                    sounds);
}

juce::String layerFor (const juce::String& sound)
{
    static const std::map<juce::String, juce::String> by { { "Leads", "pad" }, { "Pads", "pluck" }, { "Keys", "strings-ensemble" }, { "Plucks", "pad" }, { "Mallets & Bells", "pad" },
                                                           { "Strings & Brass", "choir-pad" }, { "Chords & Stabs", "pad" }, { "Vox", "pad" }, { "Vocal Words", "pad" }, { "Vocal Chops", "pad" }, { "Bass", "808" }, { "808s", "bass" },
                                                           { "Snares", "clap" }, { "Claps", "snare" }, { "Kicks", "real-kick" }, { "Hats", "shaker" }, { "Open Hats", "real-hatopen" },
                                                           { "Rims & Snaps", "clap" }, { "Percussion", "rim" } };
    const auto* s = SoundCatalog::builtIn().find (sound);
    const auto it = by.find (s != nullptr ? s->cat : juce::String ("Leads"));
    return it == by.end() ? juce::String ("pad") : it->second;
}

juce::var layerChannel (juce::var& S, const juce::var& ch, const juce::String& sound, int semitones, const SoundCatalog& sounds)
{
    const auto type = get (ch, "type").toString();
    auto* chans = get (S, "channels").getArray();
    if (! truthy (ch) || chans == nullptr || type == "vocal" || type == "audio" || ! sounds.contains (sound))
        return {};
    auto c = mkCh (sound, {}, sounds);
    const double vol = js::toNumber (get (ch, "vol"));
    js::set (c, "vol", std::round (std::max (.15, vol * .6) * 100) / 100);
    js::set (c, "pan", get (ch, "pan"));
    const auto from = get (ch, "id").toString(), to = get (c, "id").toString();
    chans->insert (chans->indexOf (ch) + 1, c);
    if (auto* ps = get (S, "patterns").getArray())
        for (auto& p : *ps)
            if (js::has (get (p, "data"), from))
            {
                auto cell = js::deepCopy (get (get (p, "data"), from.toRawUTF8()));
                if (auto* ns = get (cell, "notes").getArray())
                    for (auto& n : *ns)
                    {
                        // (never off the piano roll: then that note stays in its octave)
                        const double q = js::toNumber (get (n, "p")) + semitones;
                        if (q >= 24 && q <= 96)
                            js::set (n, "p", q);
                    }
                js::set (get (p, "data"), to, cell);
            }
    js::set (S, "sel", to);
    return c;
}

juce::Result readProjectText (const juce::String& text, ProjectFile& result, const SoundCatalog& sounds)
{
    juce::var d;
    if (js::parseJson (text, d).failed())
        return juce::Result::fail ("Could not read that file.");

    ProjectFile file;
    if (truthy (d) && truthy (get (d, "beatbench")) && truthy (get (d, "project")))
    {
        file.project = migrate (get (d, "project"), sounds);
        file.bundle = js::shallowCopy (d);
        js::remove (file.bundle, "project");
    }
    else
    {
        file.project = migrate (d, sounds);
    }
    if (file.project.isVoid())
        return juce::Result::fail ("That does not look like a Beatbench project.");
    result = std::move (file);
    return juce::Result::ok();
}

juce::String projectToJson (const juce::var& project)
{
    return js::toJson (project);
}
juce::var findById (const juce::var& list, const juce::var& id)
{
    if (auto* items = list.getArray())
        for (auto& x : *items)
            if (js::looseEquals (get (x, "id"), id))
                return x;
    return juce::var::undefined();
}

juce::var pat (const juce::var& S, const juce::var& id) { return findById (get (S, "patterns"), id); }

juce::var curPat (const juce::var& S)
{
    const auto p = pat (S, get (S, "cur"));
    return truthy (p) ? p : get (S, "patterns")[0];
}

juce::var chan (const juce::var& S, const juce::var& id) { return findById (get (S, "channels"), id); }

juce::var take (const juce::var& S, const juce::var& id) { return findById (get (S, "takes"), id); }

double stepSec (const juce::var& S) { return 60 / toNumber (S, "bpm") / 4; }

bool clipOk (const juce::var& S, const juce::var& k)
{
    return truthy (get (k, "a")) ? truthy (take (S, get (k, "a"))) : truthy (pat (S, get (k, "p")));
}

double clipSec (const juce::var& S, const juce::var& k)
{
    // Math.max(.02, k.len ?? ((t ? t.dur : 1) - (k.off || 0)))
    const auto t = take (S, get (k, "a"));
    const auto off = get (k, "off");
    const double len = js::isNullish (get (k, "len")) ? (truthy (t) ? toNumber (t, "dur") : 1.0) - (truthy (off) ? toNumber (off) : 0.0)
                                                      : toNumber (k, "len");
    return std::max (.02, len);
}

double localPos (const juce::var& S, double pos)
{
    const auto p = curPat (S);
    const double len = toNumber (p, "len");
    if (! (len > 0) || std::isnan (pos))
        return -1;
    const double st = std::floor (pos);
    if (get (S, "mode").toString() != "song")
        return std::fmod (std::fmod (st, len) + len, len) + (pos - st);
    if (pos < 0)
        return -1;
    if (auto* clips = get (S, "clips").getArray())
        for (auto& k : *clips)
            if (js::looseEquals (get (k, "p"), get (p, "id")) && st >= toNumber (k, "s") && st < toNumber (k, "s") + clipLen (S, k))
            {
                const double off = toNumber (k, "off");
                return std::fmod ((std::isnan (off) ? 0.0 : off) + st - toNumber (k, "s"), len) + (pos - st); // (k.off || 0)
            }
    return -1;
}

double clipLen (const juce::var& S, const juce::var& k)
{
    if (truthy (get (k, "a")))
        return clipSec (S, k) / stepSec (S);
    if (! js::isNullish (get (k, "len")))
        return toNumber (k, "len");
    const auto p = pat (S, get (k, "p"));
    const double len = truthy (p) ? toNumber (p, "len") : 0.0;
    return truthy (len) ? len : 16.0;
}

double songLen (const juce::var& S)
{
    double e = 64;
    if (auto* clips = get (S, "clips").getArray())
        for (auto& k : *clips)
            if (clipOk (S, k))
                e = std::max (e, toNumber (k, "s") + clipLen (S, k));
    return std::ceil (e / 16) * 16;
}

std::pair<double, double> paramRange (const juce::String& k)
{
    if (k == "pan") return { -1, 1 };
    if (k == "eq0" || k == "eq1" || k == "eq2") return { -12, 12 };
    if (k == "tune") return { -24, 24 };
    if (k == "master") return { 0, 1.2 };
    if (k == "mwid") return { 0, 2 };
    return { 0, 1 }; // vol, tone, rev, dly, drv, wid, att, rel, ascamt, and B.PR's fallback
}

std::optional<double> autoAt (const juce::var& a, double pos)
{
    const auto* p = get (a, "pts").getArray();
    if (p == nullptr || p->isEmpty())
        return std::nullopt;
    const auto s = [&] (int i) { return toNumber (p->getReference (i), "s"); };
    const auto v = [&] (int i) { return toNumber (p->getReference (i), "v"); };
    if (pos <= s (0))
        return v (0);
    for (int i = 1; i < p->size(); ++i)
        if (pos <= s (i))
        {
            const double f = (pos - s (i - 1)) / std::max (1e-6, s (i) - s (i - 1));
            return v (i - 1) + (v (i) - v (i - 1)) * f;
        }
    return v (p->size() - 1);
}
} // namespace bb::model