#include "assistant/Actions.h"
#include "model/PatternMix.h"

#include "model/Portamento.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"
#include "model/SoundCatalog.h"
#include "model/SoundLibrary.h"
#include "model/VocalPresets.h"
#include "sampler/SampleStore.h"
#include "sampler/SamplerTools.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <regex>

namespace bb::assistant
{
namespace
{
using js::get, js::set, js::toNumber, js::truthy, js::isNullish;

struct Fail
{
    juce::String msg;
};
[[noreturn]] void fail (const juce::String& m) { throw Fail { m }; }

bool has (const juce::var& a, const char* k) { return ! isNullish (get (a, k)); }
double num (const juce::var& v)
{
    // JS +v: numbers, numeric strings, booleans
    if (v.isBool())
        return static_cast<bool> (v) ? 1 : 0;
    if (v.isString())
    {
        const auto s = v.toString().trim();
        return s.isEmpty() ? 0 : s.containsOnly ("+-.0123456789eE") ? s.getDoubleValue() : std::numeric_limits<double>::quiet_NaN();
    }
    return isNullish (v) ? std::numeric_limits<double>::quiet_NaN() : static_cast<double> (v);
}
double num (const juce::var& a, const char* k) { return num (get (a, k)); }
double clamp (double v, double lo, double hi) { return std::isnan (v) ? lo : std::min (hi, std::max (lo, v)); }
// a number as JavaScript prints it (140, not 140.0)
juce::String jsNum (double v)
{
    if (std::abs (v - std::round (v)) < 1e-9 && std::abs (v) < 1e15)
        return juce::String (static_cast<juce::int64> (std::llround (v)));
    return juce::String (v, 6).trimCharactersAtEnd ("0");
}
juce::String str (const juce::var& a, const char* k) { return isNullish (get (a, k)) ? juce::String() : get (a, k).toString(); }
juce::String norm (const juce::var& v) { return model::SoundCatalog::norm (isNullish (v) ? juce::String() : v.toString()); }
bool onWord (const juce::var& v) { return (v.isBool() && static_cast<bool> (v)) || std::regex_match (v.toString().toLowerCase().toStdString(), std::regex ("true|on|yes|1")); }
int fitLen (double n) { return n <= 16 ? 16 : n <= 32 ? 32 : 64; }
juce::Array<juce::var>& arr (juce::var& o, const char* k)
{
    if (! get (o, k).isArray())
        set (o, k, juce::Array<juce::var>());
    return *get (o, k).getArray();
}
const juce::String& soundName (const juce::String& t)
{
    static const juce::String none;
    const auto* s = model::SoundCatalog::builtIn().find (t);
    return s != nullptr ? s->name : none;
}
// a preset by name: exactly, else one whose name contains it
juce::var presetNamed (const juce::Array<juce::var>& all, const juce::var& name)
{
    const auto n = norm (name);
    for (auto& p : all)
        if (norm (get (p, "name")) == n)
            return p;
    for (auto& p : all)
        if (norm (get (p, "name")).contains (n))
            return p;
    return {};
}
juce::var libFind (const model::SoundLibrary* lib, const juce::var& q)
{
    // samples.js lib.find: an id, the exact name, else the best search match
    if (lib == nullptr || isNullish (q))
        return {};
    const auto s = q.toString().trim();
    const model::SoundLibrary::Item* it = lib->item (s);
    if (it == nullptr)
        for (auto& i : lib->allItems())
            if (i.name.equalsIgnoreCase (s))
            {
                it = &i;
                break;
            }
    if (it == nullptr)
        if (const auto r = lib->search (s, 1); ! r.empty())
            it = r.front();
    if (it == nullptr)
        return {};
    auto o = js::object();
    set (o, "sid", it->sid);
    set (o, "name", it->name);
    return o;
}
} // namespace

Result run (model::ProjectState& state, const juce::Array<juce::var>& acts, Hooks& hooks)
{
    Result out;
    auto& S = state.project();
    const auto& cat = model::SoundCatalog::builtIn();
    auto ctxPat = model::curPat (S);
    bool light = false; // a change that isn't an undo step (the mode, the current pattern)
    const auto touch = [&]
    {
        if (out.before.isEmpty())
        {
            out.before = state.snap();
            state.commit();
        }
    };
    int index = -1; // the action's place in the list
    std::vector<std::pair<juce::String, juce::String>> renamed; // channels named after their new sound: the old name and the id (later actions may still say the old one)
    const auto born = [&] (const juce::var& made)
    {
        const auto as = str (acts[index], "as");
        if (as.isNotEmpty() && ! truthy (model::chan (S, as)) && ! truthy (model::findPat (S, as)))
            set (made, "id", as);
        out.made.emplace_back (index, get (made, "id").toString());
    };
    const auto patOf = [&] (const juce::var& a) -> juce::var
    {
        if (isNullish (get (a, "pattern")))
            return ctxPat;
        if (auto p = model::findPat (S, get (a, "pattern")); truthy (p))
            return p;
        touch();
        auto np = model::mkPat (get (a, "pattern").toString().substring (0, 40), 16);
        arr (S, "patterns").add (np);
        out.done.add ("Made pattern " + get (np, "name").toString());
        return np;
    };
    const auto chOf = [&] (const juce::var& name, const juce::String& want) -> juce::var
    {
        auto c = model::findCh (S, name);
        if (truthy (c))
            return c;
        auto t = model::findSound (name);
        if (t.isEmpty())
            t = want;
        if (t.isEmpty())
            return {};
        touch();
        c = model::mkCh (t);
        born (c);
        const auto n = isNullish (name) ? juce::String() : name.toString();
        // a name of its own, unless it just names the sound ("Kicks: Punchy", "kick")
        static const std::regex catName ("^[^:]{2,30}:.*");
        if (n.isNotEmpty() && norm (n) != norm (soundName (t)) && ! cat.contains (n) && ! std::regex_match (n.toStdString(), catName))
            set (c, "name", n.substring (0, 32));
        arr (S, "channels").add (c);
        out.done.add ("Added channel " + get (c, "name").toString());
        return c;
    };

    for (auto a : acts)
    {
        ++index;
        for (auto& [old, id] : renamed)
            if (const auto name = str (a, "channel"); name.equalsIgnoreCase (old))
                if (auto& all = arr (S, "channels"); std::none_of (all.begin(), all.end(), [&] (auto& c) { return get (c, "name").toString().equalsIgnoreCase (name) || get (c, "id").toString() == name; }))
                {
                    a = js::deepCopy (a);
                    set (a, "channel", id);
                    break;
                }
        try
        {
            const auto what = str (a, "do").trim();
            if (what == "guide")
            {
                out.guide.clear();
                if (auto* st = get (a, "steps").getArray())
                    for (auto& s : *st)
                        if (truthy (s) && truthy (get (s, "target")) && out.guide.size() < 6)
                            out.guide.add (s);
            }
            else if (what == "open")
            {
                const auto w = str (a, "window");
                if (juce::StringArray { "rack", "roll", "list", "mix", "voc", "sc", "smp", "graph" }.contains (w))
                {
                    if (hooks.openWindow)
                        hooks.openWindow (w);
                }
                else if (w == "browser" && hooks.showBrowser)
                    hooks.showBrowser();
                else if (w == "export" && hooks.openExport)
                    hooks.openExport();
            }
            else if (what == "tempo")
            {
                const double v = num (a, "bpm");
                if (! (v >= 40 && v <= 240))
                    fail ("tempo out of range");
                touch();
                set (S, "bpm", std::round (v * 10) / 10);
                out.done.add ("Tempo " + jsNum (toNumber (S, "bpm")) + " BPM");
            }
            else if (what == "swing")
            {
                touch();
                const double v = num (a, "amount");
                set (S, "swing", clamp (std::isnan (v) ? 0 : v, 0, .6));
                out.done.add ("Swing " + juce::String (juce::roundToInt (toNumber (S, "swing") / .6 * 100)) + "%");
            }
            else if (what == "addChannel")
            {
                const auto t = model::findSound (get (a, "sound"));
                if (t.isEmpty())
                    fail ("no sound like " + str (a, "sound"));
                touch();
                auto c = model::mkCh (t);
                born (c);
                if (truthy (get (a, "name")))
                    set (c, "name", str (a, "name").substring (0, 32));
                arr (S, "channels").add (c);
                set (S, "sel", get (c, "id"));
                out.done.add ("Added " + soundName (t) + " as " + get (c, "name").toString());
            }
            else if (what == "select") // (the tutorial's: a channel to work on)
            {
                const auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                set (S, "sel", get (c, "id"));
                light = true;
            }
            else if (what == "layer") // another sound playing the same notes, quieter
            {
                const auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                const auto t = truthy (get (a, "sound")) ? model::findSound (get (a, "sound")) : model::layerFor (get (c, "type").toString());
                if (t.isEmpty())
                    fail ("no sound like " + str (a, "sound"));
                const double oct = num (a, "octave");
                touch();
                const auto l = model::layerChannel (S, c, t, std::isnan (oct) ? 0 : 12 * static_cast<int> (clamp (oct, -2, 2)));
                if (! truthy (l))
                    fail (get (c, "name").toString() + " can't be layered");
                if (truthy (get (a, "part"))) // a part of its own: not as quiet as a layer
                    set (l, "vol", std::round (clamp (toNumber (get (l, "vol")) * 1.35, .15, 1.0) * 100) / 100);
                if (truthy (get (a, "rhythm"))) // what sounds at each of these steps, short
                    if (auto* ps = get (S, "patterns").getArray())
                        for (auto& p : *ps)
                        {
                            const auto cell = get (get (p, "data"), get (l, "id").toString().toRawUTF8());
                            const auto* ns = get (cell, "notes").getArray();
                            if (ns == nullptr || ns->isEmpty())
                                continue;
                            juce::Array<juce::var> cut;
                            for (int bar = 0; bar < 64; ++bar)
                                for (const int k : { 0, 3, 6, 8, 11, 14 })
                                    for (auto& n : *ns)
                                        if (const double at = bar * 16 + k, s = toNumber (get (n, "s")), end = s + toNumber (get (n, "l")); at >= s && at < end)
                                        {
                                            auto x = js::deepCopy (n);
                                            set (x, "s", at);
                                            set (x, "l", std::min (1.5, end - at));
                                            set (x, "v", std::round (toNumber (get (n, "v")) * (k % 8 == 0 ? 100 : 80)) / 100);
                                            cut.add (x);
                                        }
                            if (! cut.isEmpty())
                                set (cell, "notes", cut);
                        }
                out.done.add ("Layered " + get (c, "name").toString() + " with " + soundName (t));
            }
            else if (what == "hear") // learn from a song: listen to what the PC plays, or pick a file
            {
                if (hooks.hear)
                    hooks.hear (str (a, "what"));
            }
            else if (what == "lesson") // the tutorial: a genre, or empty to pick one; "stop" ends it, "continue" goes on
            {
                if (hooks.lesson)
                    hooks.lesson (str (a, "genre"));
            }
            else if (what == "plugins") // the library of free plug-ins
            {
                if (hooks.plugins)
                    hooks.plugins (str (a, "set"), str (a, "search"));
            }
            else if (what == "finish") // listen to the song, balance and master it
            {
                if (hooks.finish)
                    hooks.finish (a);
            }
            else if (what == "graph") // music from equations (graph/Graph)
            {
                if (hooks.graph)
                    hooks.graph (a);
            }
            else if (what == "aiVocal") // typed words, said or sung by a voice (ui/AiVocalWindow)
            {
                if (hooks.aiVocal)
                    hooks.aiVocal (a);
            }
            else if (what == "battle")
            {
                if (hooks.battle)
                    hooks.battle (str (a, "what"));
            }
            else if (what == "sound")
            {
                auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                if (get (c, "type").toString() == "vocal")
                    fail (get (c, "name").toString() + " is a vocal track and has no sound to swap");
                const auto t = model::findSound (get (a, "sound"));
                if (t.isEmpty())
                    fail ("no sound like " + str (a, "sound"));
                if (get (c, "type").toString() != t)
                {
                    touch();
                    const auto was = get (c, "name").toString();
                    model::renameToSound (c, soundName (t));
                    if (get (c, "name").toString() != was)
                        renamed.emplace_back (was, get (c, "id").toString());
                    set (c, "type", t);
                    set (c, "color", cat.find (t)->color);
                    out.done.add (was + " now plays " + soundName (t));
                }
            }
            else if (what == "newPattern")
            {
                touch();
                const double len = num (a, "length");
                auto p = model::mkPat ((truthy (get (a, "name")) ? str (a, "name") : "Pattern " + juce::String (arr (S, "patterns").size() + 1)).substring (0, 40),
                                       len == 16 || len == 32 || len == 64 ? len : 16);
                born (p);
                arr (S, "patterns").add (p);
                ctxPat = p;
                set (S, "cur", get (p, "id"));
                out.done.add ("New pattern " + get (p, "name").toString());
            }
            else if (what == "copyPattern") // (the built-in helper's, like the two below)
            {
                auto p = isNullish (get (a, "pattern")) ? ctxPat : model::findPat (S, get (a, "pattern"));
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                touch();
                auto copy = js::deepCopy (p);
                set (copy, "id", model::nid());
                born (copy);
                set (copy, "name", truthy (get (a, "name")) ? str (a, "name").substring (0, 40) : get (p, "name").toString() + " 2");
                arr (S, "patterns").add (copy);
                ctxPat = copy;
                set (S, "cur", get (copy, "id"));
                out.done.add ("Copied " + get (p, "name").toString() + " to " + get (copy, "name").toString());
            }
            else if (what == "deletePattern")
            {
                auto p = isNullish (get (a, "pattern")) ? ctxPat : model::findPat (S, get (a, "pattern"));
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                auto& pats = arr (S, "patterns");
                if (pats.size() < 2)
                    fail ("a project needs at least one pattern");
                touch();
                const auto id = get (p, "id").toString();
                auto& clips = arr (S, "clips");
                for (int i = clips.size(); --i >= 0;)
                    if (get (clips[i], "p").toString() == id)
                        clips.remove (i);
                const int at = pats.indexOf (p);
                pats.remove (at);
                if (get (S, "cur").toString() == id)
                    set (S, "cur", get (pats[std::min (at, pats.size() - 1)], "id"));
                ctxPat = model::curPat (S);
                out.done.add ("Deleted pattern " + get (p, "name").toString());
            }
            else if (what == "patternLength") // a longer pattern repeats what was in it
            {
                auto p = isNullish (get (a, "pattern")) ? ctxPat : model::findPat (S, get (a, "pattern"));
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                touch();
                const int was = static_cast<int> (toNumber (p, "len")), len = fitLen (num (a, "length"));
                set (p, "len", len);
                if (auto* d = get (p, "data").getDynamicObject())
                    for (auto& [id, x] : d->getProperties())
                    {
                        auto c = model::cell (p, id.toString());
                        auto& steps = arr (c, "steps");
                        for (int i = std::max (1, was); i < steps.size(); ++i)
                            steps.set (i, steps[i % std::max (1, was)]);
                        auto& notes = arr (c, "notes");
                        for (int i = notes.size(); --i >= 0;)
                        {
                            const auto n = notes[i];
                            if (toNumber (n, "s") >= len)
                                notes.remove (i);
                            else
                            {
                                for (int at = std::max (1, was); at < len; at += std::max (1, was))
                                {
                                    auto again = js::deepCopy (n);
                                    set (again, "s", toNumber (n, "s") + at);
                                    notes.add (again);
                                }
                                set (n, "l", std::min (toNumber (n, "l"), len - toNumber (n, "s")));
                            }
                        }
                    }
                out.done.add (get (p, "name").toString() + " is " + juce::String (len / 16) + (len > 16 ? " bars" : " bar") + " long");
            }
            else if (what == "startAt")
            {
                touch();
                const double bar = std::max (1.0, std::round (num (a, "bar")));
                set (S, "start", bar - 1);
                out.done.add ("Playback starts at bar " + jsNum (bar));
            }
            else if (what == "renamePattern")
            {
                auto p = isNullish (get (a, "pattern")) ? ctxPat : model::findPat (S, get (a, "pattern"));
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                const auto nm = str (a, "name").replace ("\t", " ").replace ("\n", " ").trim().substring (0, 40);
                if (nm.isEmpty())
                    fail ("renamePattern needs a name");
                touch();
                const auto was = get (p, "name").toString();
                set (p, "name", nm);
                const auto col = get (a, "color");
                if (col.isString() && std::regex_match (col.toString().toStdString(), std::regex ("^#[0-9a-fA-F]{6}$")))
                    set (p, "color", col.toString().toLowerCase());
                out.done.add (was == nm ? nm + " recolored" : "Renamed " + was + " to " + nm);
            }
            else if (what == "selectPattern")
            {
                auto p = model::findPat (S, get (a, "pattern"));
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                ctxPat = p;
                set (S, "cur", get (p, "id"));
                light = true;
            }
            else if (what == "steps")
            {
                auto p = patOf (a);
                auto c = chOf (get (a, "channel"), "kick");
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                if (get (c, "type").toString() == "vocal")
                    fail (get (c, "name").toString() + " is a vocal track (takes, not steps)");
                const auto st = str (a, "steps").removeCharacters (" \t\n|");
                touch();
                const bool empty = get (p, "data").getDynamicObject() == nullptr || get (p, "data").getDynamicObject()->getProperties().isEmpty();
                if (st.length() > toNumber (p, "len") && empty)
                    set (p, "len", fitLen (st.length()));
                auto cell = model::cell (p, get (c, "id").toString());
                const bool binary = st.containsOnly ("01") && st.isNotEmpty();
                const auto val = [&] (juce::juce_wchar ch) -> double
                {
                    if (ch == 0)
                        return 0;
                    if (ch == 'x' || ch == 'X' || ch == '#' || ch == '*' || (binary && ch == '1'))
                        return 1;
                    if (ch == 'o' || ch == 'O')
                        return .55;
                    if (ch >= '1' && ch <= '9')
                        return std::round ((ch - '0') / 9.0 * 100) / 100;
                    return 0;
                };
                auto& steps = arr (cell, "steps");
                const int len = static_cast<int> (toNumber (p, "len"));
                while (steps.size() < len)
                    steps.add (0);
                for (int i = 0; i < len; ++i)
                    steps.set (i, val (i < st.length() ? st[i] : 0));
                set (S, "cur", get (p, "id"));
                ctxPat = p;
                out.done.add (get (c, "name").toString() + " steps in " + get (p, "name").toString());
            }
            else if (what == "notes")
            {
                auto p = patOf (a);
                auto c = chOf (get (a, "channel"), "lead");
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                if (get (c, "type").toString() == "vocal")
                    fail (get (c, "name").toString() + " is a vocal track (takes, not notes); use a Vox sound for vocal chops");
                juce::Array<juce::var> ns;
                if (auto* list = get (a, "notes").getArray())
                    for (auto& n : *list)
                    {
                        juce::var pp, s, l, v, b;
                        if (auto* r = n.getArray())
                        {
                            pp = r->size() > 0 ? (*r)[0] : juce::var();
                            s = r->size() > 1 ? (*r)[1] : juce::var();
                            l = r->size() > 2 ? (*r)[2] : juce::var();
                            v = r->size() > 3 ? (*r)[3] : juce::var();
                            b = r->size() > 4 ? (*r)[4] : juce::var();
                        }
                        else
                        {
                            const auto first = [&] (std::initializer_list<const char*> ks)
                            {
                                for (auto k : ks)
                                    if (has (n, k))
                                        return get (n, k);
                                return juce::var();
                            };
                            pp = first ({ "note", "pitch", "p" });
                            s = first ({ "start", "s" });
                            l = first ({ "length", "len", "l" });
                            v = first ({ "velocity", "vel", "v" });
                            b = first ({ "bend", "b" });
                        }
                        auto pitch = model::parseNote (pp);
                        if (! pitch)
                            continue;
                        int m = *pitch;
                        while (m < 24)
                            m += 12;
                        while (m > 96)
                            m -= 12;
                        const auto q8 = [] (double x) { return std::round (x * 8) / 8; };
                        const double sv = num (s), lv = num (l);
                        auto nn = js::object();
                        set (nn, "p", m);
                        set (nn, "s", std::max (0.0, q8 (std::isnan (sv) ? 0 : sv)));
                        set (nn, "l", std::max (.125, q8 (std::isnan (lv) || lv == 0 ? 1 : lv)));
                        set (nn, "v", clamp (isNullish (v) ? .8 : num (v), .05, 1));
                        const double bv = num (b);
                        if (const double bd = clamp (std::round ((std::isnan (bv) ? 0 : bv) * 10) / 10, -12, 12); bd != 0)
                            set (nn, "b", bd);
                        ns.add (nn);
                    }
                if (ns.isEmpty())
                    fail ("no usable notes");
                touch();
                double end = 0;
                for (auto& n : ns)
                    end = std::max (end, toNumber (n, "s") + toNumber (n, "l"));
                if (end > toNumber (p, "len") && end <= 64)
                {
                    set (p, "len", fitLen (end));
                    if (auto* d = get (p, "data").getDynamicObject())
                        for (auto& [id, x] : d->getProperties())
                            model::cell (p, id.toString());
                }
                auto cell = model::cell (p, get (c, "id").toString());
                const double len = toNumber (p, "len");
                for (auto& n : ns)
                {
                    set (n, "s", std::min (toNumber (n, "s"), len - 1));
                    set (n, "l", std::min (toNumber (n, "l"), len - toNumber (n, "s")));
                }
                if (get (a, "replace").isBool() && ! static_cast<bool> (get (a, "replace")))
                    for (auto& n : ns)
                        arr (cell, "notes").add (n);
                else
                    set (cell, "notes", ns);
                set (S, "cur", get (p, "id"));
                set (S, "sel", get (c, "id"));
                ctxPat = p;
                out.done.add (juce::String (ns.size()) + " notes for " + get (c, "name").toString() + " in " + get (p, "name").toString());
            }
            else if (what == "place")
            {
                auto p = has (a, "pattern") ? model::findPat (S, get (a, "pattern")) : ctxPat;
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                const int tracks = arr (S, "tracks").size();
                const double tv = num (a, "track"), bv = num (a, "bar"), rv = num (a, "repeat");
                const int t = static_cast<int> (clamp ((std::isnan (tv) || tv == 0 ? 1 : tv) - 1, 0, tracks - 1));
                const double s0 = std::max (0.0, ((std::isnan (bv) || bv == 0 ? 1 : bv) - 1) * 16);
                const int n = static_cast<int> (clamp (std::isnan (rv) || rv == 0 ? 1 : rv, 1, 32));
                touch();
                const double plen = toNumber (p, "len");
                auto& clips = arr (S, "clips");
                for (int i = 0; i < n; ++i)
                {
                    const double s = s0 + i * plen;
                    bool there = false;
                    for (auto& k : clips)
                        there = there || (toNumber (k, "t") == t && toNumber (k, "s") == s && get (k, "p").toString() == get (p, "id").toString());
                    if (! there)
                        clips.add (js::obj ({ { "t", t }, { "s", s }, { "p", get (p, "id") } }));
                }
                set (S, "bars", std::max (toNumber (S, "bars"), std::ceil ((s0 + n * plen) / 16) + 4));
                out.done.add ("Placed " + get (p, "name").toString() + juce::String (juce::CharPointer_UTF8 (" \xc3\x97")) + juce::String (n) + " on track "
                              + juce::String (t + 1) + " from bar " + jsNum (s0 / 16 + 1));
            }
            else if (what == "clearSong")
            {
                touch();
                set (S, "clips", juce::Array<juce::var>());
                out.done.add ("Cleared the playlist");
            }
            else if (what == "shiftSong") // room at the start: every block and automation point moves later
            {
                const double by = clamp (std::round (num (a, "bars")), 1, 64) * 16;
                touch();
                for (auto& k : arr (S, "clips"))
                    set (k, "s", toNumber (k, "s") + by);
                for (auto& lane : arr (S, "autos"))
                    for (auto& pt : arr (lane, "pts"))
                        set (pt, "s", toNumber (pt, "s") + by);
                set (S, "bars", toNumber (S, "bars") + by / 16);
                out.done.add ("Moved the song " + jsNum (by / 16) + " bars later");
            }
            else if (what == "leaveOut") // some channels rest from one bar of the song to another
            {
                juce::StringArray ids, names;
                if (const auto* list = get (a, "channels").getArray())
                    for (auto& x : *list)
                        if (const auto c = model::findCh (S, x); truthy (c))
                        {
                            ids.add (get (c, "id").toString());
                            names.add (get (c, "name").toString());
                        }
                const double from = (std::max (1.0, num (a, "from")) - 1) * 16, to = (num (a, "to") - 1) * 16;
                if (ids.isEmpty() || ! (to > from))
                    fail ("nothing to leave out");
                const auto plays = [] (const juce::var& p, const juce::String& id)
                {
                    const auto cell = get (get (p, "data"), id.toRawUTF8());
                    const auto* st = get (cell, "steps").getArray();
                    return get (cell, "notes").size() > 0 || (st != nullptr && std::any_of (st->begin(), st->end(), [] (auto& v) { return toNumber (v) > 0; }));
                };
                touch();
                std::map<juce::String, juce::String> without; // a pattern, and it without them ("": nothing is left)
                auto& clips = arr (S, "clips");
                int changed = 0;
                for (int i = clips.size(); --i >= 0;)
                {
                    const auto k = clips[i];
                    const auto p = model::findPat (S, get (k, "p"));
                    if (truthy (get (k, "a")) || ! truthy (p))
                        continue;
                    const double s = toNumber (k, "s"), len = model::clipLen (S, k), plen = std::max (1.0, toNumber (p, "len")), was = has (k, "off") ? toNumber (k, "off") : 0;
                    const double x = std::max (s, from), y = std::min (s + len, to);
                    if (y <= x || std::none_of (ids.begin(), ids.end(), [&] (auto& id) { return plays (p, id); }))
                        continue;
                    const auto pid = get (p, "id").toString();
                    if (without.count (pid) == 0)
                    {
                        bool rest = false;
                        for (auto& c : arr (S, "channels"))
                            rest = rest || (! ids.contains (get (c, "id").toString()) && plays (p, get (c, "id").toString()));
                        if (! rest)
                            without[pid] = {};
                        else
                        {
                            auto copy = js::deepCopy (p);
                            set (copy, "id", model::nid());
                            born (copy);
                            set (copy, "name", (get (p, "name").toString() + " without " + (names.size() > 2 ? juce::String ("some") : names.joinIntoString (", "))).substring (0, 40));
                            for (auto& id : ids)
                                js::remove (get (copy, "data"), id.toRawUTF8());
                            arr (S, "patterns").add (copy);
                            without[pid] = get (copy, "id").toString();
                        }
                    }
                    const auto piece = [&] (double a0, double a1, const juce::String& of)
                    {
                        if (a1 <= a0 || of.isEmpty())
                            return;
                        auto n = js::obj ({ { "t", get (k, "t") }, { "s", a0 }, { "p", of }, { "len", a1 - a0 } });
                        if (const double off = std::fmod (was + a0 - s, plen); off > 0)
                            set (n, "off", off);
                        clips.add (n);
                    };
                    clips.remove (i);
                    piece (s, x, pid);
                    piece (x, y, without[pid]);
                    piece (y, s + len, pid);
                    ++changed;
                }
                if (changed == 0)
                    fail (names.joinIntoString (", ") + " doesn't play there in the song");
                out.done.add (names.joinIntoString (", ") + " left out of the song from bar " + jsNum (from / 16 + 1) + " to " + jsNum (to / 16));
            }
            else if (what == "repeatSong") // what is in the playlist again, until it is so many bars long
            {
                const double to = clamp (std::round (num (a, "bars")), 1, 400) * 16;
                auto& clips = arr (S, "clips");
                double end = 0;
                for (auto& k : clips)
                    end = std::max (end, toNumber (k, "s") + model::clipLen (S, k));
                end = std::ceil (end / 16) * 16;
                if (end < 16)
                    fail ("the playlist is empty");
                touch();
                const auto once = clips;
                for (double at = end; at < to; at += end)
                    for (auto& k : once)
                        if (toNumber (k, "s") + at < to)
                        {
                            auto again = js::deepCopy (k);
                            set (again, "s", toNumber (k, "s") + at);
                            if (has (again, "id"))
                                set (again, "id", model::nid());
                            clips.add (again);
                        }
                set (S, "bars", std::max (toNumber (S, "bars"), to / 16 + 4));
                out.done.add ("The song is " + jsNum (to / 16) + " bars long");
            }
            else if (what == "mix")
            {
                auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                touch();
                auto mix = model::mixOf (S, model::stripIn (S, get (c, "id").toString())); // (a mix of its own in the open pattern?)
                const auto put = [&] (const char* from, const char* to, double lo, double hi, bool round = false)
                {
                    if (has (a, from))
                        set (model::isMixKey (to) ? mix : c, to, round ? std::round (clamp (num (a, from), lo, hi)) : clamp (num (a, from), lo, hi));
                };
                put ("vol", "vol", 0, 1);
                put ("pan", "pan", -1, 1);
                put ("reverb", "rev", 0, 1);
                put ("delay", "dly", 0, 1);
                put ("tone", "tone", 0, 1);
                put ("drive", "drv", 0, 1);
                put ("width", "wid", 0, 1);
                put ("tune", "tune", -24, 24, true);
                put ("attack", "att", 0, 1);
                put ("release", "rel", 0, 1);
                if (has (a, "glide"))
                    set (c, "glide", model::glideKnob (clamp (num (a, "glide"), 0, 1000) / 1000));
                if (has (a, "legato"))
                    set (c, "glideLeg", truthy (get (a, "legato")));
                if (const auto eq = get (a, "eq"); truthy (eq))
                {
                    auto& e = arr (mix, "eq");
                    while (e.size() < 3)
                        e.add (0);
                    int i = 0;
                    for (auto k : { "low", "mid", "high" })
                    {
                        if (has (eq, k))
                            e.set (i, clamp (num (eq, k), -12, 12));
                        ++i;
                    }
                }
                if (has (a, "mute"))
                    set (c, "mute", truthy (get (a, "mute")));
                if (has (a, "solo"))
                    set (c, "solo", truthy (get (a, "solo")));
                out.done.add ("Mix for " + get (c, "name").toString());
            }
            else if (what == "scale")
            {
                touch();
                const auto sc = str (a, "scale").toLowerCase();
                if (sc == "off")
                    set (S, "scale", "off");
                else
                {
                    if (model::scaleSteps (sc) == nullptr)
                        fail ("unknown scale " + str (a, "scale"));
                    set (S, "scale", sc);
                }
                if (const auto k = model::keyIndex (get (a, "key")))
                    set (S, "key", *k);
                out.done.add (get (S, "scale").toString() == "off" ? juce::String ("Scale highlight off")
                                                                    : "Key " + model::noteNames()[static_cast<size_t> (static_cast<int> (toNumber (S, "key")))] + " " + get (S, "scale").toString());
            }
            else if (what == "mode")
            {
                set (S, "mode", str (a, "value") == "song" ? "song" : "pattern");
                light = true;
                if (hooks.modeChanged)
                    hooks.modeChanged();
            }
            else if (what == "sidechain")
            {
                auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                const auto s = truthy (get (a, "source")) ? model::findCh (S, get (a, "source")) : juce::var();
                if (truthy (get (a, "source")) && ! truthy (s))
                    fail ("no source " + str (a, "source"));
                if (truthy (s) && get (s, "id") == get (c, "id"))
                    fail ("a channel cannot duck itself");
                touch();
                auto mix = model::mixOf (S, model::stripIn (S, get (c, "id").toString()));
                model::setDuck (mix, truthy (s) ? get (s, "id").toString() : juce::String(), has (a, "amount") ? std::optional<double> (clamp (num (a, "amount"), 0, 1)) : std::nullopt,
                                has (a, "release") ? std::optional<double> (clamp (num (a, "release"), .04, .6)) : std::nullopt);
                out.done.add (truthy (s) ? get (c, "name").toString() + " ducks when " + get (s, "name").toString() + " plays" : "Sidechain off for " + get (c, "name").toString());
            }
            else if (what == "automate")
            {
                const auto k = str (a, "param").toLowerCase();
                const bool isM = str (a, "channel").equalsIgnoreCase ("master") || k == "master";
                const auto c = isM ? juce::var() : model::findCh (S, get (a, "channel"));
                if (! isM && ! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                const auto kk = isM ? juce::String ("master") : k;
                if (! isM && ! model::autoKeys().contains (kk))
                    fail ("cannot automate " + str (a, "param"));
                std::vector<std::pair<double, double>> pts;
                if (auto* list = get (a, "points").getArray())
                    for (auto& p : *list)
                        if (auto* r = p.getArray(); r != nullptr && r->size() >= 2)
                        {
                            const double b = num ((*r)[0]), v = num ((*r)[1]);
                            if (std::isfinite (v))
                                pts.push_back ({ std::max (0.0, std::round (((std::isnan (b) || b == 0 ? 1 : b) - 1) * 16 * 4) / 4), clamp (v, 0, 1) });
                        }
                std::stable_sort (pts.begin(), pts.end(), [] (auto& x, auto& y) { return x.first < y.first; });
                if (pts.empty())
                    fail ("no automation points");
                touch();
                const auto ch = isM ? juce::String ("g") : get (c, "id").toString();
                auto& autos = arr (S, "autos");
                for (int i = autos.size(); --i >= 0;)
                    if (get (autos[i], "ch").toString() == ch && get (autos[i], "k").toString() == kk)
                        autos.remove (i);
                juce::Array<juce::var> pv;
                for (auto& [s, v] : pts)
                    pv.add (js::obj ({ { "s", s }, { "v", v } }));
                auto lane = js::obj ({ { "id", model::nid() }, { "ch", ch }, { "k", kk }, { "pts", pv } });
                autos.add (lane);
                set (S, "bars", std::max (toNumber (S, "bars"), std::ceil (pts.back().first / 16) + 2));
                out.done.add ("Automation for " + model::autoName (S, lane) + " (" + juce::String (static_cast<int> (pts.size())) + " points)");
            }
            else if (what == "groove")
            {
                auto p = has (a, "pattern") ? model::findPat (S, get (a, "pattern")) : ctxPat;
                if (! truthy (p))
                    fail ("no pattern " + str (a, "pattern"));
                static const std::map<juce::String, juce::String> names { { "none", "No groove" }, { "shuffle", "Shuffle (MPC)" }, { "triplet", "Triplet swing" },
                                                                          { "laid", "Laid back" }, { "push", "Push (rushed)" }, { "drunk", "Drunk (loose, human)" } };
                const auto t = has (a, "type") ? str (a, "type") : juce::String ("none");
                if (names.count (t) == 0)
                    fail ("unknown groove " + str (a, "type"));
                touch();
                const auto old = get (p, "groove");
                set (p, "groove", js::obj ({ { "type", t }, { "amt", has (a, "amount") ? clamp (num (a, "amount"), 0, 1) : truthy (old) && has (old, "amt") ? toNumber (old, "amt") : .5 } }));
                out.done.add (t == "none" ? "Groove off for " + get (p, "name").toString() : names.at (t) + " groove on " + get (p, "name").toString());
            }
            else if (what == "master")
            {
                touch();
                if (has (a, "vol"))
                    set (S, "master", clamp (num (a, "vol"), 0, 1.2));
                if (has (a, "width"))
                    set (S, "mwid", clamp (num (a, "width"), 0, 2));
                auto clip = get (S, "clip");
                if (! clip.isObject())
                {
                    clip = js::obj ({ { "mode", "off" }, { "drive", 0 } });
                    set (S, "clip", clip);
                }
                if (const auto m = str (a, "clip"); m == "off" || m == "soft" || m == "hard")
                    set (clip, "mode", m);
                if (has (a, "clipDrive"))
                    set (clip, "drive", clamp (num (a, "clipDrive"), 0, 1));
                out.done.add ("Master settings");
            }
            else if (what == "loop")
            {
                touch();
                if (truthy (get (a, "off")) || ! has (a, "from"))
                {
                    set (S, "loop", juce::var());
                    out.done.add ("Loop removed");
                }
                else
                {
                    const double fv = num (a, "from"), tv = num (a, "to");
                    const double f = std::max (1.0, std::isnan (fv) || fv == 0 ? 1 : fv);
                    const double t = std::max (f + .25, std::isnan (tv) || tv == 0 ? f + 1 : tv);
                    set (S, "loop", js::obj ({ { "a", std::round ((f - 1) * 16) }, { "b", std::round ((t - 1) * 16) } }));
                    out.done.add ("Loop from bar " + jsNum (f) + " to " + jsNum (t));
                }
            }
            else if (what == "metronome")
            {
                const bool on = truthy (get (a, "on"));
                if (! hooks.setMetronome)
                    fail ("the metronome isn't in the desktop app yet");
                hooks.setMetronome (on);
                out.done.add (on ? "Metronome on" : "Metronome off");
            }
            else if (what == "play")
            {
                if (hooks.play)
                    hooks.play();
            }
            else if (what == "stop")
            {
                if (hooks.stop)
                    hooks.stop();
            }
            else if (what == "undo" || what == "redo")
            {
                if (hooks.undo)
                    hooks.undo (what == "redo");
            }
            else if (what == "clear")
            {
                auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                auto p = patOf (a);
                touch();
                if (auto* d = get (p, "data").getDynamicObject())
                    d->removeProperty (get (c, "id").toString());
                out.done.add ("Cleared " + get (c, "name").toString() + " in " + get (p, "name").toString());
            }
            else if (what == "rename")
            {
                const auto to = str (a, "to").substring (0, 40);
                if (to.isEmpty())
                    fail ("no new name");
                auto o = has (a, "channel") ? model::findCh (S, get (a, "channel")) : model::findPat (S, get (a, "pattern"));
                if (! truthy (o))
                    fail ("nothing to rename");
                touch();
                out.done.add ("Renamed " + get (o, "name").toString() + " to " + to);
                set (o, "name", to);
                if (has (a, "channel"))
                    set (o, "ownName", true); // (it stays when the sound changes)
            }
            else if (what == "deleteChannel")
            {
                auto c = model::findCh (S, get (a, "channel"));
                if (! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                touch();
                const auto id = get (c, "id").toString();
                auto& chans = arr (S, "channels");
                for (int i = chans.size(); --i >= 0;)
                    if (get (chans[i], "id").toString() == id)
                        chans.remove (i);
                for (auto& p : arr (S, "patterns"))
                    if (auto* d = get (p, "data").getDynamicObject())
                        d->removeProperty (id);
                if (get (c, "type").toString() == "vocal")
                {
                    auto& takes = arr (S, "takes");
                    for (int i = takes.size(); --i >= 0;)
                        if (get (takes[i], "ch").toString() == id)
                            takes.remove (i);
                    auto& clips = arr (S, "clips");
                    for (int i = clips.size(); --i >= 0;)
                        if (truthy (get (clips[i], "a")) && ! truthy (model::take (S, get (clips[i], "a"))))
                            clips.remove (i);
                }
                if (get (S, "sel").toString() == id)
                    set (S, "sel", chans.isEmpty() ? juce::var() : get (chans[0], "id"));
                out.done.add ("Deleted " + get (c, "name").toString());
            }
            else if (what == "autoSidechain")
            {
                touch();
                auto o = model::ascEnsure (S);
                bool custom = false;
                if (truthy (get (a, "preset")))
                {
                    auto all = model::ascPresets();
                    all.addArray (hooks.userAscPresets);
                    const auto pr = presetNamed (all, get (a, "preset"));
                    if (! truthy (pr))
                        fail ("no sidechain preset " + str (a, "preset"));
                    model::ascApply (o, pr);
                }
                set (o, "on", has (a, "on") ? truthy (get (a, "on")) : true);
                if (const auto dep = has (a, "depth") ? get (a, "depth") : get (a, "amount"); ! isNullish (dep))
                {
                    set (o, "amt", clamp (num (dep), 0, 1));
                    custom = true;
                }
                if (has (a, "length"))
                {
                    static const std::map<juce::String, int> LEN { { "1/16", 1 }, { "1/8", 2 }, { "1/8 dotted", 3 }, { "3/16", 3 }, { "1/4", 4 }, { "beat", 4 },
                                                                   { "1/4 dotted", 6 }, { "3/8", 6 }, { "1/2", 8 }, { "1 bar", 16 }, { "bar", 16 } };
                    const auto k = str (a, "length").trim().toLowerCase();
                    const double v = LEN.count (k) != 0 ? LEN.at (k) : num (a, "length");
                    if (! (v == 1 || v == 2 || v == 3 || v == 4 || v == 6 || v == 8 || v == 16))
                        fail ("unknown length " + str (a, "length"));
                    set (o, "len", v);
                    custom = true;
                }
                else if (has (a, "release"))
                {
                    const double r = num (a, "release");
                    set (o, "len", r <= .1 ? 1 : r <= .26 ? 2 : r <= .45 ? 4 : 8);
                    custom = true;
                }
                if (truthy (get (a, "shape")))
                {
                    const auto k = str (a, "shape").toLowerCase();
                    const auto& shapes = model::ascShapes();
                    if (shapes.count (k) == 0)
                        fail ("unknown shape " + str (a, "shape"));
                    juce::Array<juce::var> pts;
                    for (auto& [x, y, t] : shapes.at (k))
                        pts.add (juce::Array<juce::var> { x, y, t });
                    set (o, "curve", pts);
                    set (o, "shape", k);
                    custom = true;
                }
                if (auto* cv = get (a, "curve").getArray(); cv != nullptr && cv->size() >= 2)
                {
                    std::vector<std::array<double, 3>> pts;
                    for (auto& q : *cv)
                        if (auto* r = q.getArray(); r != nullptr && r->size() >= 2 && std::isfinite (num ((*r)[1])))
                        {
                            const double x = num ((*r)[0]), t = r->size() > 2 ? num ((*r)[2]) : 0;
                            pts.push_back ({ clamp (std::isnan (x) ? 0 : x, 0, 1), clamp (num ((*r)[1]), 0, 1), clamp (std::isnan (t) ? 0 : t, -1, 1) });
                        }
                    std::stable_sort (pts.begin(), pts.end(), [] (auto& p, auto& q) { return p[0] < q[0]; });
                    if (pts.size() < 2)
                        fail ("a curve needs two points or more");
                    pts.front()[0] = 0;
                    pts.back()[0] = 1;
                    juce::Array<juce::var> pv;
                    for (auto& p : pts)
                        pv.add (juce::Array<juce::var> { p[0], p[1], p[2] });
                    set (o, "curve", pv);
                    set (o, "shape", "custom");
                    custom = true;
                }
                const auto trig = has (a, "trigger") ? get (a, "trigger") : get (a, "source");
                if (! isNullish (trig))
                {
                    const auto v = trig.isArray() ? juce::String() : trig.toString().toLowerCase();
                    if (v == "kick" || v == "auto")
                        set (o, "src", "auto");
                    else if (v == "rhythm")
                        set (o, "src", "rhythm");
                    else if (v == "beat" || v == "half")
                    {
                        set (o, "src", "rhythm");
                        juce::Array<juce::var> st;
                        for (int i = 0; i < 16; ++i)
                            st.add (i % (v == "beat" ? 4 : 2) != 0 ? 0 : 1);
                        set (o, "steps", st);
                    }
                    else
                    {
                        juce::Array<juce::var> names;
                        if (trig.isArray())
                            names = *trig.getArray();
                        else
                            names.add (trig);
                        juce::Array<juce::var> ids;
                        for (auto& n : names)
                        {
                            const auto c = model::findCh (S, n);
                            if (! truthy (c))
                                fail ("no channel " + (trig.isArray() ? juce::JSON::toString (trig, true) : trig.toString()));
                            ids.add (get (c, "id"));
                        }
                        set (o, "src", "chans");
                        set (o, "trig", ids);
                    }
                    custom = true;
                }
                if (has (a, "rhythm"))
                {
                    const auto st = str (a, "rhythm").removeCharacters (" \t\n|");
                    if (st.length() < 4)
                        fail ("a rhythm needs 16 steps");
                    juce::Array<juce::var> steps;
                    for (int i = 0; i < 16; ++i)
                    {
                        const auto c = st[i % st.length()];
                        steps.add (c == 'x' || c == 'X' || c == '1' || c == '#' || c == '*' ? 1.0 : c == 'o' || c == 'O' ? .5 : 0.0);
                    }
                    set (o, "steps", steps);
                    if (isNullish (trig))
                        set (o, "src", "rhythm");
                    custom = true;
                }
                if (has (a, "band"))
                {
                    const auto v = str (a, "band").toLowerCase();
                    set (o, "band", v.contains ("low") ? "low" : v.contains ("high") ? "high" : "full");
                    const double xo = toNumber (o, "xover");
                    if (get (o, "band").toString() == "high" && xo < 600 && ! has (a, "crossover"))
                        set (o, "xover", 1800);
                    if (get (o, "band").toString() == "low" && xo > 600 && ! has (a, "crossover"))
                        set (o, "xover", 180);
                    custom = true;
                }
                if (has (a, "crossover"))
                {
                    set (o, "xover", std::round (clamp (num (a, "crossover"), 40, 4000)));
                    custom = true;
                }
                if (has (a, "velocity"))
                {
                    set (o, "vel", truthy (get (a, "velocity")));
                    custom = true;
                }
                if (has (a, "timing"))
                {
                    set (o, "off", clamp (num (a, "timing") / 1000, -.04, .04));
                    custom = true;
                }
                auto chans = get (o, "chans");
                if (! chans.isObject())
                {
                    chans = js::object();
                    set (o, "chans", chans);
                }
                const auto setCh = [&] (const juce::var& n, double d)
                {
                    const auto c = model::findCh (S, n);
                    if (! truthy (c))
                        fail ("no channel " + n.toString());
                    const auto id = get (c, "id").toString();
                    if (d > 0)
                        set (chans, id, js::obj ({ { "on", true }, { "depth", clamp (d, 0, 1) } }));
                    else
                    {
                        auto x = truthy (get (chans, id)) ? js::deepCopy (get (chans, id)) : js::object();
                        set (x, "on", false);
                        set (chans, id, x);
                    }
                    custom = true;
                };
                if (auto* m = get (a, "channels").getDynamicObject())
                    for (auto& [n, d] : m->getProperties())
                        setCh (n.toString(), num (d));
                if (auto* ex = get (a, "exclude").getArray())
                    for (auto& n : *ex)
                        setCh (n, 0);
                if (auto* in = get (a, "include").getArray())
                    for (auto& n : *in)
                        if (const auto c = model::findCh (S, n); truthy (c))
                        {
                            const auto id = get (c, "id").toString();
                            auto x = truthy (get (chans, id)) ? js::deepCopy (get (chans, id)) : js::object();
                            set (x, "on", true);
                            set (chans, id, x);
                            custom = true;
                        }
                if (truthy (get (a, "smartDepths")))
                {
                    model::ascSmart (S, o);
                    custom = true;
                }
                if (truthy (get (a, "fitLength")))
                {
                    model::ascFit (S, o);
                    custom = true;
                }
                if (custom)
                    set (o, "preset", "Custom");
                // autopilot: what was asked for here by name becomes the user's, the rest it keeps managing
                auto ap = get (o, "ap");
                if (! ap.isObject())
                {
                    ap = js::obj ({ { "on", false } });
                    set (o, "ap", ap);
                }
                if (! get (ap, "locks").isObject())
                    set (ap, "locks", js::obj ({ { "chans", js::object() } }));
                if (has (a, "autopilot"))
                {
                    set (ap, "on", truthy (get (a, "autopilot")));
                    if (truthy (get (ap, "on")))
                        set (ap, "locks", js::obj ({ { "chans", js::object() } }));
                    else if (auto* cs = get (o, "chans").getDynamicObject())
                        for (auto& [id, x] : cs->getProperties())
                            js::remove (x, "ap");
                }
                if (const auto f = str (a, "feel").toLowerCase(); f == "clean" || f == "groove" || f == "pump")
                    set (ap, "feel", f);
                if (truthy (get (ap, "on")))
                {
                    if (truthy (get (a, "preset")) || truthy (get (a, "shape")) || truthy (get (a, "curve")) || has (a, "length") || has (a, "release") || truthy (get (a, "fitLength")))
                        model::ascOwn (o, "shape");
                    if (has (a, "crossover"))
                        model::ascOwn (o, "xover");
                    juce::Array<juce::var> named;
                    if (auto* m = get (a, "channels").getDynamicObject())
                        for (auto& [n, d] : m->getProperties())
                            named.add (n.toString());
                    for (auto k : { "exclude", "include" })
                        if (auto* l = get (a, k).getArray())
                            named.addArray (*l);
                    for (auto& n : named)
                        if (const auto c = model::findCh (S, n); truthy (c))
                            model::ascOwn (o, "chan", get (c, "id").toString());
                    if (truthy (get (a, "smartDepths")))
                        for (auto& c : model::ascCandidates (S, o))
                            model::ascOwn (o, "chan", get (c, "id").toString());
                    if (hooks.runAutopilot)
                    {
                        const bool fresh = truthy (get (a, "listen"));
                        juce::Timer::callAfterDelay (50, [h = hooks.runAutopilot, fresh] { h (fresh); });
                    }
                }
                if (truthy (get (a, "followSong")) && hooks.followSong)
                    juce::Timer::callAfterDelay (80, [f = hooks.followSong, t = hooks.toast]
                    {
                        const auto r = f();
                        if (! r.first && t)
                            t (r.second);
                    });
                const bool on = truthy (get (o, "on"));
                out.done.add (on ? "Automatic sidechain on" + (get (o, "preset").toString() != "Custom" ? " (" + get (o, "preset").toString() + ")" : juce::String())
                                       + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + model::ascSummary (S)
                                 : juce::String ("Automatic sidechain off"));
            }
            else if (what == "sampler")
            {
                auto c = has (a, "channel") ? model::findCh (S, get (a, "channel")) : juce::var();
                juce::String bounce;
                if (has (a, "channel") && ! truthy (c))
                    fail ("no channel " + str (a, "channel"));
                if (truthy (c) && get (c, "type").toString() == "vocal")
                    fail (get (c, "name").toString() + " is a vocal track (it plays takes)");
                touch();
                const double bpm = toNumber (S, "bpm");
                if (has (a, "sample"))
                {
                    if (const auto it = libFind (hooks.library, get (a, "sample")); truthy (it))
                    {
                        const auto sid = get (it, "sid").toString(), nm = get (it, "name").toString();
                        if (! truthy (c))
                        {
                            c = model::mkSampler (sid, nm);
                            set (c, "color", sampler::sampleColour (nm));
                            arr (S, "channels").add (c);
                            out.done.add ("Added the sampler " + get (c, "name").toString());
                        }
                        else
                        {
                            sampler::setSample (c, sid, nm, get (c, "type").toString() == "sampler", std::nullopt, true, bpm);
                            out.done.add (get (c, "name").toString() + " plays " + nm);
                        }
                    }
                    else
                    {
                        bounce = model::findSound (get (a, "sample"));
                        if (bounce.isEmpty())
                            fail ("nothing called " + str (a, "sample") + " in My sounds or the sound library");
                    }
                }
                if (! truthy (c))
                {
                    c = model::mkSampler (juce::var(), truthy (get (a, "name")) ? str (a, "name") : juce::String ("Sampler"));
                    arr (S, "channels").add (c);
                    out.done.add ("Added the sampler " + get (c, "name").toString());
                }
                if (get (c, "type").toString() != "sampler")
                {
                    if (bounce.isEmpty())
                        fail (get (c, "name").toString() + " plays a built-in sound; give it a sample from My sounds first");
                    set (c, "type", "sampler");
                    set (c, "smp", model::smpFill());
                }
                if (truthy (get (a, "name")))
                    set (c, "name", str (a, "name").substring (0, 32));
                auto m = get (c, "smp");
                const auto N = [&] (const char* k, double lo, double hi)
                {
                    const double x = num (a, k);
                    if (! std::isfinite (x))
                        fail ("not a number: " + str (a, k));
                    return clamp (x, lo, hi);
                };
                if (has (a, "start"))
                    set (m, "s", N ("start", 0, .999));
                if (has (a, "end"))
                    set (m, "e", N ("end", .001, 1));
                if (has (a, "fadeIn"))
                    set (m, "fi", N ("fadeIn", 0, 30));
                if (has (a, "fadeOut"))
                    set (m, "fo", N ("fadeOut", 0, 30));
                if (has (a, "reverse") && onWord (get (a, "reverse")) != truthy (get (m, "rev")))
                {
                    const auto fl = [] (double x) { return 1 - x; };
                    const double s0 = toNumber (m, "s"), e0 = toNumber (m, "e"), la = toNumber (m, "la"), lb = toNumber (m, "lb"), fi = toNumber (m, "fi"), fo = toNumber (m, "fo");
                    set (m, "s", fl (e0));
                    set (m, "e", fl (s0));
                    set (m, "la", fl (lb));
                    set (m, "lb", fl (la));
                    set (m, "fi", fo);
                    set (m, "fo", fi);
                    if (auto* pts = get (get (m, "sl"), "pts").getArray())
                    {
                        juce::Array<juce::var> r;
                        for (int i = pts->size(); --i >= 0;)
                            r.add (fl (toNumber (pts->getReference (i))));
                        set (get (m, "sl"), "pts", r);
                        juce::Array<juce::var> pitch;
                        for (int i = r.size(); i >= 0; --i)
                            pitch.add (sampler::slicePitch (m, i));
                        set (get (m, "sl"), "pitch", pitch);
                    }
                    set (m, "rev", ! truthy (get (m, "rev")));
                }
                if (has (a, "normalize"))
                    set (m, "norm", onWord (get (a, "normalize")));
                if (has (a, "cutItself"))
                    set (m, "cut", onWord (get (a, "cutItself")));
                if (has (a, "root"))
                {
                    const auto r = model::parseNote (get (a, "root"));
                    if (! r)
                        fail ("unknown note " + str (a, "root"));
                    set (m, "root", clamp (*r, 12, 108));
                }
                if (has (a, "tune"))
                    set (c, "tune", std::round (N ("tune", -24, 24)));
                if (has (a, "fine"))
                    set (m, "fine", N ("fine", -100, 100));
                if (has (a, "gain"))
                    set (m, "gain", N ("gain", -24, 24));
                auto env = get (m, "env");
                if (has (a, "envelope"))
                    set (env, "on", onWord (get (a, "envelope")));
                for (auto [k, f, hi] : { std::tuple { "attack", "a", 4.0 }, { "decay", "d", 4.0 }, { "release", "r", 4.0 }, { "sustain", "s", 1.0 } })
                    if (has (a, k))
                    {
                        set (env, f, N (k, 0, hi));
                        set (env, "on", true);
                    }
                auto flt = get (m, "flt");
                if (has (a, "filter"))
                {
                    static const std::map<juce::String, juce::String> t { { "off", "off" }, { "none", "off" }, { "lp", "lp" }, { "lowpass", "lp" }, { "low-pass", "lp" },
                                                                          { "low", "lp" }, { "hp", "hp" }, { "highpass", "hp" }, { "high-pass", "hp" }, { "high", "hp" },
                                                                          { "bp", "bp" }, { "bandpass", "bp" }, { "band", "bp" } };
                    const auto f = str (a, "filter").toLowerCase();
                    if (t.count (f) == 0)
                        fail ("unknown filter " + str (a, "filter"));
                    set (flt, "type", t.at (f));
                }
                if (has (a, "cutoff"))
                {
                    set (flt, "cut", N ("cutoff", 0, 1));
                    if (get (flt, "type").toString() == "off")
                        set (flt, "type", "lp");
                }
                if (has (a, "resonance"))
                    set (flt, "res", N ("resonance", 0, 1));
                if (has (a, "loop"))
                {
                    set (m, "loop", onWord (get (a, "loop")));
                    if (truthy (get (m, "loop")) && ! has (a, "loopStart") && ! has (a, "loopEnd"))
                    {
                        set (m, "la", get (m, "s"));
                        set (m, "lb", get (m, "e"));
                    }
                }
                if (has (a, "loopStart"))
                {
                    set (m, "la", N ("loopStart", 0, 1));
                    set (m, "loop", true);
                }
                if (has (a, "loopEnd"))
                {
                    set (m, "lb", N ("loopEnd", 0, 1));
                    set (m, "loop", true);
                }
                if (has (a, "crossfade"))
                    set (m, "xf", N ("crossfade", 0, 2));
                auto fit = get (m, "fit");
                if (has (a, "fit"))
                {
                    const auto f = str (a, "fit").toLowerCase();
                    double beats = 0;
                    if (f == "auto")
                        beats = -1;
                    else if (f != "off" && f != "0")
                    {
                        beats = f.getDoubleValue();
                        if (! (beats == 1 || beats == 2 || beats == 4 || beats == 8 || beats == 16 || beats == 32))
                            fail ("fit to 1, 2, 4, 8, 16 or 32 beats (or auto/off), not " + str (a, "fit"));
                    }
                    set (fit, "beats", beats);
                }
                if (has (a, "fitMode"))
                {
                    const auto f = str (a, "fitMode").toLowerCase();
                    if (f != "stretch" && f != "resample")
                        fail ("fitMode is stretch or resample");
                    set (fit, "mode", f);
                }
                m = model::smpFill (m);
                set (c, "smp", m);
                auto sl = get (m, "sl");
                bool chop = false;
                if (has (a, "chop"))
                {
                    static const std::map<juce::String, juce::String> by { { "equal", "equal" }, { "beats", "beats" }, { "beat", "beats" },
                                                                           { "hits", "trans" }, { "transients", "trans" }, { "trans", "trans" } };
                    const auto v = str (a, "chop").toLowerCase();
                    if (v == "off" || v == "false")
                        set (sl, "on", false);
                    else
                    {
                        if (by.count (v) == 0)
                            fail ("chop by equal, beats or hits, not " + str (a, "chop"));
                        set (sl, "on", true);
                        set (sl, "by", by.at (v));
                        set (m, "cut", true);
                        chop = true;
                    }
                }
                if (has (a, "slices"))
                {
                    set (sl, "n", std::round (N ("slices", 2, 32)));
                    chop = truthy (get (sl, "on"));
                }
                if (has (a, "every"))
                {
                    const double e = num (a, "every");
                    set (sl, "div", e == 1 || e == 2 || e == 4 || e == 8 ? e : 4);
                    chop = truthy (get (sl, "on"));
                }
                if (has (a, "sensitivity"))
                {
                    set (sl, "sens", N ("sensitivity", 0, 1));
                    chop = truthy (get (sl, "on"));
                }
                // the slices need the sample's audio: it's on disk here, so they are made at once
                const bool noPts = ! get (sl, "pts").isArray() || get (sl, "pts").getArray()->isEmpty();
                if (get (m, "sid").toString().isNotEmpty() && (chop || (truthy (get (sl, "on")) && noPts && ! truthy (get (sl, "man")))))
                    sampler::autoSlice (m, bpm);
                if (auto* sp = get (a, "slicePitch").getArray()) // [[slice, semitones], ...], slices from 1
                    for (auto& x : *sp)
                        if (x.size() > 1)
                            sampler::setSlicePitch (m, juce::roundToInt (num (x[0])) - 1, num (x[1]));
                if (has (a, "sliceKeepLength"))
                    set (sl, "keep", onWord (get (a, "sliceKeepLength")));
                if (truthy (get (a, "makePattern")) && truthy (get (sl, "on")))
                    if (const int n = sampler::slicePattern (S, c); n > 0)
                        out.done.add (juce::String (n) + " slices written into " + get (model::curPat (S), "name").toString());
                set (S, "sel", get (c, "id"));
                out.openSmp = get (c, "id").toString();
                if (bounce.isNotEmpty())
                {
                    if (hooks.bounceInto)
                        juce::Timer::callAfterDelay (40, [h = hooks.bounceInto, id = out.openSmp, bounce] { h (id, bounce); });
                    out.done.add ("Sampling " + soundName (bounce) + " into " + get (c, "name").toString());
                }
                else
                    out.done.add (get (c, "name").toString() + ": sampler settings set");
            }
            else if (what == "vocalTrack")
            {
                touch();
                int n = 0;
                for (auto& x : arr (S, "channels"))
                    n += get (x, "type").toString() == "vocal" ? 1 : 0;
                auto c = model::mkVocal ((truthy (get (a, "name")) ? str (a, "name") : n > 0 ? "Vocals " + juce::String (n + 1) : juce::String ("Vocals")).substring (0, 32));
                if (hooks.newVocal)
                    hooks.newVocal (c);
                arr (S, "channels").add (c);
                set (S, "sel", get (c, "id"));
                out.done.add ("Added the vocal track " + get (c, "name").toString());
                out.openVoc = get (c, "id").toString();
            }
            else if (what == "vocal")
            {
                juce::Array<juce::var> vs;
                for (auto& x : arr (S, "channels"))
                    if (get (x, "type").toString() == "vocal")
                        vs.add (x);
                juce::var c;
                if (has (a, "channel"))
                {
                    const auto f = model::findCh (S, get (a, "channel"));
                    for (auto& x : vs)
                        if (! truthy (c) && truthy (f) && get (x, "id") == get (f, "id"))
                            c = x;
                    for (auto& x : vs)
                        if (! truthy (c) && norm (get (x, "name")).contains (norm (get (a, "channel"))))
                            c = x;
                }
                else if (! vs.isEmpty())
                    c = vs[0];
                if (! truthy (c))
                    fail (vs.isEmpty() ? juce::String ("there is no vocal track yet") : "no vocal track " + str (a, "channel"));
                touch();
                if (truthy (get (a, "preset")))
                {
                    auto all = model::vocalPresets();
                    all.addArray (hooks.userVocPresets);
                    const auto pr = presetNamed (all, get (a, "preset"));
                    if (! truthy (pr))
                        fail ("no vocal preset " + str (a, "preset"));
                    model::vocalPresetInto (c, pr);
                }
                auto vox = get (c, "vox");
                auto T = get (vox, "tune"), F = get (vox, "fx"), Hm = get (vox, "harm"), Cl = get (vox, "clean");
                bool custom = false;
                juce::String said;
                if (has (a, "autotune"))
                {
                    set (T, "on", truthy (get (a, "autotune")));
                    custom = true;
                }
                if (has (a, "key"))
                {
                    const auto kv = str (a, "key").toLowerCase();
                    if (kv == "detect")
                    {
                        const auto r = hooks.detectKey ? hooks.detectKey (c) : std::nullopt;
                        if (! r)
                            fail ("no sung notes to detect the key from yet (record or import a take first)");
                        set (T, "key", r->first);
                        set (T, "scale", r->second ? "minor" : "major");
                        said = get (c, "name").toString() + ": sung in " + model::noteNames()[static_cast<size_t> (r->first)] + (r->second ? " minor" : " major") + ", auto-tune uses it";
                    }
                    else if (kv == "auto")
                        set (T, "key", "auto");
                    else if (const auto k = model::keyIndex (get (a, "key")))
                        set (T, "key", *k);
                    else
                        fail ("unknown key " + str (a, "key"));
                }
                if (has (a, "scale"))
                {
                    const auto v = str (a, "scale").toLowerCase();
                    if (v != "auto" && v != "off" && model::scaleSteps (v) == nullptr)
                        fail ("unknown scale " + str (a, "scale"));
                    set (T, "scale", v);
                    set (T, "notes", juce::var());
                }
                if (has (a, "notes"))
                {
                    std::array<int, 12> m {};
                    juce::StringArray parts;
                    parts.addTokens (str (a, "notes"), " ,", "");
                    parts.removeEmptyStrings();
                    for (auto& n : parts)
                    {
                        const auto k = model::keyIndex (n);
                        if (! k)
                            fail ("unknown note " + n);
                        m[static_cast<size_t> (*k)] = 1;
                    }
                    if (std::none_of (m.begin(), m.end(), [] (int x) { return x != 0; }))
                        fail ("no notes given");
                    juce::String s;
                    for (auto x : m)
                        s << x;
                    set (T, "scale", "custom");
                    set (T, "notes", s);
                }
                const auto put = [&] (juce::var& o, const char* from, const char* to, double lo, double hi, double scale = 1)
                {
                    if (has (a, from))
                    {
                        set (o, to, clamp (num (a, from) / scale, lo, hi));
                        custom = true;
                    }
                };
                put (T, "speed", "speed", 0, .2, 1000);
                put (T, "amount", "amt", 0, 1);
                put (T, "humanize", "human", 0, 1);
                put (T, "flex", "flex", 0, 1);
                put (T, "naturalVibrato", "natvib", 0, 2);
                static const std::vector<std::tuple<const char*, const char*, double, double>> FK {
                    { "pitch", "pitch", -12, 12 }, { "formant", "formant", -12, 12 }, { "robot", "robot", 0, 1 }, { "vocoder", "vocoder", 0, 1 }, { "whisper", "whisper", 0, 1 },
                    { "growl", "growl", 0, 1 }, { "crush", "crush", 0, 1 }, { "bitcrush", "crush", 0, 1 }, { "radio", "radio", 0, 1 }, { "alien", "alien", 0, 1 },
                    { "doubler", "double", 0, 1 }, { "octave", "octave", 0, 1 }, { "octaveDown", "octave", 0, 1 }, { "octaveUp", "octup", 0, 1 }, { "vibrato", "vib", 0, 1 },
                    { "vibratoSpeed", "vibRate", 3, 9 }, { "compress", "comp", 0, 1 }, { "deesser", "deess", 0, 1 }, { "air", "air", 0, 1 }, { "tone", "tone", -1, 1 } };
                for (auto& [k, f, lo, hi] : FK)
                    if (has (a, k))
                    {
                        const double v = clamp (num (a, k), lo, hi);
                        set (F, f, juce::String (f) == "pitch" ? std::round (v) : v);
                        custom = true;
                    }
                const auto HV = [] (const juce::var& v) -> juce::String
                {
                    const auto t = v.toString().toLowerCase().trim();
                    if (t == "off" || t == "none" || t == "no")
                        return "off";
                    std::smatch mm;
                    const auto s = t.toStdString();
                    if (! std::regex_search (s, mm, std::regex ("(\\d)(?:st|nd|rd|th)?|octave")))
                        throw Fail { "unknown harmony " + v.toString() };
                    const juce::String n = mm.str (0) == "octave" ? juce::String ("8") : juce::String (mm.str (1));
                    if (! juce::String ("34568").contains (n))
                        throw Fail { "unknown harmony " + v.toString() };
                    return (std::regex_search (s, std::regex ("below|under|down|lower|-")) ? "-" : "+") + n;
                };
                if (has (a, "harmony"))
                {
                    set (Hm, "a", HV (get (a, "harmony")));
                    custom = true;
                }
                if (has (a, "harmony2"))
                {
                    set (Hm, "b", HV (get (a, "harmony2")));
                    custom = true;
                }
                put (Hm, "harmonyLevel", "level", 0, 1);
                put (Hm, "harmonyWidth", "width", 0, 1);
                put (Hm, "harmonyLoose", "loose", 0, 1);
                if (has (a, "noiseCancel"))
                    set (Cl, "on", truthy (get (a, "noiseCancel")));
                static const std::vector<std::tuple<const char*, const char*, double, double>> CK {
                    { "noiseReduction", "amt", 0, 1 }, { "sensitivity", "sens", 0, 1 }, { "gate", "gate", 0, 1 }, { "breaths", "breath", 0, 1 }, { "lowCut", "low", 0, 200 } };
                bool cleanAsked = has (a, "noiseCancel");
                for (auto& [k, f, lo, hi] : CK)
                    if (has (a, k))
                    {
                        set (Cl, f, clamp (num (a, k), lo, hi));
                        set (Cl, "on", true);
                        cleanAsked = true;
                    }
                if (has (a, "hum"))
                {
                    const auto h = str (a, "hum").toLowerCase();
                    if (! juce::StringArray { "auto", "off", "50", "60" }.contains (h))
                        fail ("unknown hum setting " + str (a, "hum"));
                    set (Cl, "hum", h);
                    set (Cl, "on", true);
                    cleanAsked = true;
                }
                if (custom)
                    set (vox, "preset", "Custom");
                const auto nm = get (c, "name").toString();
                const auto cleanSaid = cleanAsked ? nm + ": noise cancel " + (truthy (get (Cl, "on")) ? "on" : "off") : juce::String();
                if (said.isNotEmpty())
                    out.done.add (said);
                else if (custom)
                    out.done.add (nm + ": voice settings changed");
                else if (truthy (get (a, "preset")))
                    out.done.add (nm + ": " + get (vox, "preset").toString());
                else if (cleanSaid.isNotEmpty())
                    out.done.add (cleanSaid);
                else
                {
                    const auto key = get (T, "key");
                    const auto sc = get (T, "scale").toString();
                    out.done.add ((nm + ": tuned to " + (key.toString() == "auto" ? juce::String ("the song key") : model::noteNames()[static_cast<size_t> (static_cast<int> (key) % 12)])
                                   + " " + (sc == "auto" ? juce::String() : sc == "custom" ? juce::String ("its own notes") : sc))
                                      .trim());
                }
                if (said.isNotEmpty() && cleanSaid.isNotEmpty())
                    out.done.add (cleanSaid);
                out.openVoc = get (c, "id").toString();
            }
            else if (what.isNotEmpty())
                fail ("unknown action " + what);
        }
        catch (const Fail& f)
        {
            out.errors.add (f.msg);
        }
    }
    if (out.before.isNotEmpty() || light)
        state.changed();
    return out;
}
} // namespace bb::assistant
