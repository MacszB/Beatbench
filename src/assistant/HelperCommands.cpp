#include "assistant/HelperCommands.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <cmath>
#include <map>
#include <regex>
#include <set>

namespace bb::assistant
{
namespace
{
using js::obj;
using juce::String;

// ---------------------------------------------------------------------------
// matching words
const std::wregex& compiled (const wchar_t* re)
{
    static std::map<std::wstring, std::wregex> cache; // (message thread only)
    const auto it = cache.find (re);
    return it != cache.end() ? it->second : cache.emplace (re, std::wregex (re, std::regex::ECMAScript | std::regex::icase)).first->second;
}
bool has (const String& t, const wchar_t* re) { return std::regex_search (std::wstring (t.toWideCharPointer()), compiled (re)); }
// the groups of the first match (0: all of it); empty when it doesn't match
juce::StringArray match (const String& t, const wchar_t* re)
{
    std::wsmatch m;
    const std::wstring w (t.toWideCharPointer());
    juce::StringArray out;
    if (std::regex_search (w, m, compiled (re)))
        for (auto& g : m)
            out.add (String (g.str().c_str()));
    return out;
}
String replaced (const String& t, const wchar_t* re, const wchar_t* with)
{
    return String (std::regex_replace (std::wstring (t.toWideCharPointer()), compiled (re), std::wstring (with)).c_str());
}

// ---------------------------------------------------------------------------
// what people call the channels
struct Kind
{
    const wchar_t* re;
    juce::StringArray cats; // the sound categories it means
    const char* sound;      // the sound to add when there is none
};
const std::vector<Kind>& kinds()
{
    static const std::vector<Kind> k {
        { L"\\b(open(ed)?.?hats?|open hi.?hats?)\\b", { "Open Hats" }, "openhat" },
        { L"\\b(kicks?|kick ?drums?|bass ?drums?)\\b", { "Kicks" }, "kick" },
        { L"\\b(snares?|snare ?drums?)\\b", { "Snares" }, "snare" },
        { L"\\b(hand)?claps?\\b", { "Claps" }, "clap" },
        { L"\\b(rims?|rim ?shots?|snaps?|finger ?snaps?)\\b", { "Rims & Snaps" }, "rim" },
        { L"\\b(hi.?hats?|high.?hats?|hats?|hh)\\b", { "Hats" }, "hat" },
        { L"\\b(cymbals?|crash(es)?|rides?)\\b", { "Cymbals" }, "crash" },
        { L"\\btoms?\\b", { "Toms" }, "tom" },
        { L"\\b(perc|percs|percussions?|shakers?|tambourines?|congas?|bongos?|cow ?bells?|maracas?)\\b", { "Percussion" }, "shaker" },
        { L"\\b808s?\\b", { "808s", "Bass" }, "808" },
        { L"\\b(bass|basses|bass ?lines?|sub|sub ?bass|low ?end)\\b", { "Bass", "808s" }, "bass" },
        { L"\\b(leads?|synths?|melod(y|ies)|top ?lines?|hooks?|riffs?)\\b", { "Leads", "Plucks", "Mallets & Bells", "Strings & Brass" }, "lead" },
        { L"\\b(plucks?|guitars?|harps?|banjos?|ukuleles?)\\b", { "Plucks" }, "pluck" },
        { L"\\b(keys|keyboards?|pianos?|organs?|rhodes|electric pianos?|e.?pianos?)\\b", { "Keys" }, "keys" },
        { L"\\b(pads?|atmospheres?|ambien(ce|t)s?)\\b", { "Pads" }, "pad" },
        { L"\\b(chords?|harmon(y|ies)|progressions?)\\b", { "Pads", "Keys", "Chords & Stabs" }, "pad" },
        { L"\\b(bells?|mallets?|marimbas?|vibraphones?|xylophones?|kalimbas?)\\b", { "Mallets & Bells" }, "bell" },
        { L"\\b(strings|violins?|cellos?|violas?|orchestras?|brass|trumpets?|trombones?|horns?|sax(es|ophones?)?|flutes?|clarinets?)\\b", { "Strings & Brass" }, "strings" },
        { L"\\b(vox|choirs?|vocal chops?)\\b", { "Vox" }, "vox" },
        { L"\\b(fx|sfx|risers?|sweeps?|impacts?|sound effects?)\\b", { "FX" }, "riser" },
    };
    return k;
}
using Cats = juce::StringArray;
const juce::StringArray& drumCats()
{
    static const juce::StringArray d { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Percussion", "Toms", "Cymbals" };
    return d;
}
constexpr auto drumsRe = L"\\b(drums?|drum ?kits?|drum ?beats?|the beat|percussion section)\\b";
constexpr auto allRe = L"\\b(everything|every channel|all (of )?(the )?(channels?|tracks?|sounds?|instruments?|of (it|them))|all of (it|them)|the lot)\\b";
constexpr auto masterRe = L"\\b(master|the (whole |entire |full )?(song|mix|track|project)|overall|whole thing|main volume|total volume)\\b";
constexpr auto itRe = L"\\b(it|its|it's|that|this|them|those|these|same)\\b";

String catOf (const juce::var& ch)
{
    const auto* s = model::SoundCatalog::builtIn().find (js::get (ch, "type").toString());
    return s != nullptr ? s->cat : String();
}
String plain (const String& s) { return replaced (s.toLowerCase(), L"[^a-z0-9#]+", L" ").trim(); }
String nameOf (const juce::var& ch) { return js::get (ch, "name").toString(); }
String idOf (const juce::var& ch) { return js::get (ch, "id").toString(); }

struct Targets
{
    std::vector<juce::var> list;
    bool master = false, all = false, drums = false;
    String missing; // a kind of sound that was named, but the project has none
    bool any() const { return master || ! list.empty(); }
    String names() const
    {
        if (master)
            return "the whole song";
        if (all)
            return "every channel";
        if (drums)
            return "the drums";
        juce::StringArray n;
        for (auto& c : list)
            n.add ("the " + nameOf (c));
        if (n.size() > 3)
            return String (n.size()) + " channels";
        const auto last = n[n.size() - 1];
        n.remove (n.size() - 1);
        return n.isEmpty() ? last : n.joinIntoString (", ") + " and " + last;
    }
};

// The channels a text names: by their own names first, else by the kind of sound.
Targets targetsIn (const String& text, const juce::var& S)
{
    Targets r;
    const auto* chans = js::get (S, "channels").getArray();
    if (chans == nullptr)
        return r;
    auto t = " " + plain (text) + " ";
    const auto addOnce = [&r] (const juce::var& c)
    {
        for (auto& x : r.list)
            if (idOf (x) == idOf (c))
                return;
        r.list.push_back (c);
    };
    if (has (t, allRe))
    {
        r.all = true;
        for (auto& c : *chans)
            r.list.push_back (c);
        return r;
    }
    // the longest names first, so "Bass Drum" isn't also "Bass"
    std::vector<juce::var> byLength (chans->begin(), chans->end());
    std::stable_sort (byLength.begin(), byLength.end(), [] (auto& a, auto& b) { return nameOf (a).length() > nameOf (b).length(); });
    for (auto& c : byLength)
    {
        const auto n = plain (nameOf (c));
        if (n.length() < 2)
            continue;
        for (const auto& form : { n, n + "s", n.endsWith ("s") ? n.dropLastCharacters (1) : n })
            if (t.contains (" " + form + " "))
            {
                t = t.replace (" " + form + " ", "  ");
                addOnce (c);
                break;
            }
    }
    for (auto& k : kinds())
    {
        if (! has (t, k.re))
            continue;
        t = replaced (t, k.re, L" ");
        // the first category it means that the project has
        bool found = false;
        for (auto& cat : k.cats)
        {
            for (auto& c : *chans)
                if (catOf (c) == cat)
                {
                    addOnce (c);
                    found = true;
                }
            if (found)
                break;
        }
        if (! found && r.missing.isEmpty())
            r.missing = k.sound;
    }
    if (has (t, L"\\b(vocals?|voices?|singing|vox)\\b"))
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "vocal")
                addOnce (c);
    if (r.list.empty() && r.missing.isEmpty() && has (t, L"\\b(vocals?|voices?|singing)\\b"))
        r.missing = "vocal";
    if (r.list.empty() && has (t, drumsRe))
    {
        for (auto& c : *chans)
            if (drumCats().contains (catOf (c)))
                r.list.push_back (c);
        r.drums = ! r.list.empty();
    }
    if (r.list.empty() && r.missing.isEmpty() && has (t, masterRe))
        r.master = true;
    return r;
}

// what a text says besides naming channels
String besidesNames (const String& text, const juce::var& S)
{
    auto t = " " + plain (text) + " ";
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (const auto n = plain (nameOf (c)); n.length() > 1)
                t = t.replace (" " + n + " ", "  ").replace (" " + n + "s ", "  ");
    for (auto& k : kinds())
        t = replaced (t, k.re, L" ");
    t = replaced (replaced (t, drumsRe, L" "), allRe, L" ");
    return replaced (t, L"\\b(the|my|a|an|some|both|on|to|of|for|in|vocals?|voice|channel|track|sound|master|song|mix|it|that|this)\\b", L" ").trim();
}

// a sound of the library by a description ("a real piano", "dark pad"); empty: none like that
String soundFor (const String& what)
{
    auto q = replaced (what.toLowerCase(), L"\\b(an?|the|some|my|of|kind|sort|nice|good|cool|new|another|more|little|sounds?|instruments?|channels?|tracks?|one|please|called|for|me|in|to|here|there|well)\\b", L" ");
    const bool organic = has (q, L"\\b(real|live|acoustic|organic|natural|recorded|human)\\b");
    const bool synthetic = has (q, L"\\b(synthetic|electronic|digital|fake)\\b");
    q = replaced (q, L"\\b(real|live|acoustic|organic|natural|recorded|human|synthetic|electronic|digital|fake)\\b", L" ");
    q = replaced (q, L"\\bsaxophones?\\b", L"sax").trim();
    if (q.length() < 2)
        return {};
    const auto& cat = model::SoundCatalog::builtIn();
    if (! synthetic && has (q, L"^(grand )?pianos?$") && cat.contains ("real-grand"))
        return "real-grand";
    if (organic || synthetic)
        if (const auto r = cat.search (q, 1, organic ? model::SoundNature::organic : model::SoundNature::synthetic); ! r.empty())
            return r.front()->id;
    return model::findSound (q);
}
String soundNameOf (const String& id)
{
    const auto* s = model::SoundCatalog::builtIn().find (id);
    return s != nullptr ? s->name : id;
}

// ---------------------------------------------------------------------------
struct Reply
{
    juce::StringArray say;
    juce::Array<juce::var> acts;
    void act (std::initializer_list<std::pair<const char*, juce::var>> f)
    {
        auto o = js::object();
        for (auto& [k, v] : f)
            js::set (o, k, v);
        acts.add (o);
    }
};

struct Context
{
    const juce::var& S;
    std::vector<String> last;                 // the channels the last part was about ("it")
    std::map<String, double> now {};          // values already changed in this message: "chId.key"
    std::optional<Targets> instead {};        // the last command again, for these
    double value (const juce::var& ch, const char* key, double dflt)
    {
        if (const auto it = now.find (idOf (ch) + "." + key); it != now.end())
            return it->second;
        const auto v = js::get (ch, key);
        return js::isNullish (v) ? dflt : js::toNumber (v);
    }
    // what a part is about: what it names, "it" (the last one, or the selected channel), else nothing
    Targets resolve (const String& t, bool orSelected)
    {
        if (instead)
            return *instead;
        auto r = targetsIn (t, S);
        if (r.any() || r.missing.isNotEmpty())
            return r;
        if (! last.empty())
        {
            for (auto& id : last)
                if (const auto c = model::chan (S, id); js::truthy (c))
                    r.list.push_back (c);
        }
        else if (orSelected || has (t, itRe))
            if (const auto c = model::chan (S, js::get (S, "sel")); js::truthy (c))
                r.list.push_back (c);
        return r;
    }
    void about (const Targets& t)
    {
        last.clear();
        for (auto& c : t.list)
            last.push_back (idOf (c));
    }
};

constexpr auto upRe = L"\\b(more|up|increase|raise|boost|add|louder|extra|crank|higher|bigger|give|put|some|heavier|stronger|bump|pump up|push)\\b";
constexpr auto downRe = L"\\b(less|down|decrease|reduce|lower|cut|quieter|softer|tame|smaller|lighter|weaker|drop|tone down|pull|back off|too (much|loud|high))\\b";
constexpr auto offRe = L"\\b(no|remove|without|kill|get rid of|take (off|out|away)|turn off|off|zero|dry|none|delete|clear|stop)\\b";

double amountOf (const String& t)
{
    if (has (t, L"\\b(a lot|lots|much|way|really|super|tons|heaps|very|massively?|loads|huge|far|completely)\\b"))
        return 2;
    if (has (t, L"\\b(slight(ly)?|a (little|tiny)? ?(bit|touch|tad|hair)|a little|tiny|subtle|gently|somewhat)\\b"))
        return .5;
    return 1;
}
std::optional<double> percentIn (const String& t)
{
    if (const auto m = match (t, L"(\\d+(?:\\.\\d+)?) ?(%|percent)"); ! m.isEmpty())
        return m[1].getDoubleValue() / 100;
    if (has (t, L"\\b(max|maximum|full|all the way up)\\b"))
        return 1.0;
    if (has (t, L"\\b(half|halfway)\\b"))
        return .5;
    return std::nullopt;
}
String pct (double v) { return String (juce::roundToInt (v * 100)) + "%"; }

// ---------------------------------------------------------------------------
// "mute the kick", "more reverb on the lead", "the bass is too loud", "pan the hats left"
bool mixCommand (const String& t, Context& cx, Reply& r)
{
    const double amt = amountOf (t);
    const auto setAll = [&] (const Targets& tg, const char* act, const char* key, double dflt, double lo, double hi, const std::function<double (double)>& f, juce::Array<double>& got)
    {
        for (auto& c : tg.list)
        {
            const double v = std::round (std::clamp (f (cx.value (c, key, dflt)), lo, hi) * 1000) / 1000;
            cx.now[idOf (c) + "." + key] = v;
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { act, v } });
            got.add (v);
        }
        cx.about (tg);
    };
    const auto noSuch = [&] (const Targets& tg)
    {
        if (tg.missing == "vocal")
        {
            r.say.add ("There are no vocals in this project yet. The vocal studio (F8) records or imports them.");
            return true;
        }
        r.say.add ("There's no " + soundNameOf (tg.missing).toLowerCase() + " in this project. Say \"add a " + soundNameOf (tg.missing).toLowerCase() + "\" to get one.");
        return true;
    };

    // --- "turn off the hats", "turn them back on"
    if (const auto m = match (t, L"^(?:turn|switch) (?:(off|on)\\b(.*)|(.*?)(?: back)? (off|on))$"); ! m.isEmpty())
    {
        const auto what = m[2] + m[3];
        const bool on = (m[1] + m[4]).equalsIgnoreCase ("on");
        if (const auto tg = targetsIn (what, cx.S); (! tg.list.empty() || has (what, itRe)) && besidesNames (replaced (what, L"\\b(back|them|those|these)\\b", L" "), cx.S).isEmpty())
            return mixCommand ((on ? "unmute " : "mute ") + what.trim(), cx, r);
    }
    // --- mute and solo
    if (const auto m = match (t, L"\\b(unmute|un.?mute|mute|silence|kill|unsolo|un.?solo|solo|isolate|only (hear|play)|just (hear|play))\\b"); ! m.isEmpty())
    {
        const auto w = m[1];
        const bool solo = w.contains ("solo") || w == "isolate" || w.startsWith ("only") || w.startsWith ("just");
        const bool on = ! w.startsWith ("un") && ! has (t, L"\\b(off|no more|stop)\\b");
        auto tg = ! on && ! targetsIn (t, cx.S).any() && cx.last.empty() ? targetsIn ("everything", cx.S) : cx.resolve (t, true);
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        if (tg.master)
            tg = targetsIn ("everything", cx.S);
        for (auto& c : tg.list)
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { solo ? "solo" : "mute", on } });
        cx.about (tg);
        r.say.add (solo ? (on ? "Only " + tg.names() + " can be heard now. Say \"unsolo\" to hear the rest again." : "Solo is off for " + tg.names() + ".")
                        : (on ? "Muted " + tg.names() + "." : "Unmuted " + tg.names() + "."));
        return true;
    }

    struct Fx
    {
        const wchar_t* re;
        const char *act, *key, *name;
        double dflt, step;
    };
    static const std::vector<Fx> fx {
        { L"\\b(reverb|verb|spacious|roomy|wetter|room sound|hall|cathedral|space|distant|far away)\\b", "reverb", "rev", "reverb", 0, .2 },
        { L"\\b(delay|echo(es|ey)?|ping.?pong)\\b", "delay", "dly", "delay", 0, .2 },
        { L"\\b(distort(ion|ed)?|overdrive|drive|saturat(e|ed|ion)|grit|gritt(y|ier)|crunch(y|ier)?|dirt(y|ier)?|fuzz(y)?|warm(er|th)?)\\b", "drive", "drv", "drive", 0, .2 },
        { L"\\b(wid(e|er|th)|stereo|narrow(er)?|mono)\\b", "width", "wid", "stereo width", 0, .25 },
    };
    const bool eqWords = has (t, L"\\b(eq|equali[sz]e|low ?end|lows|low (freq|frequenc)|mids?|mid.?range|highs|treble|top ?end|air|airy|muddy|mud|boomy|boxy|harsh|shrill|tinny|sibilan(t|ce)|thin|fat(ter)?|thick(er)?|full(er)?|crisp(er)?|sparkle)\\b");

    // --- effects
    for (auto& f : fx)
    {
        if (! has (t, f.re))
            continue;
        const auto rest = replaced (t, f.re, L" ");
        const auto tg = [&]
        {
            // ("reverb on the bass": what is left names the channel)
            auto x = cx.instead ? *cx.instead : targetsIn (rest, cx.S);
            return x.any() || x.missing.isNotEmpty() ? x : cx.resolve (rest, has (t, upRe) || has (t, downRe) || has (t, offRe) || percentIn (t));
        }();
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        const String key (f.key);
        const bool nobody = ! cx.instead && cx.last.empty() && ! has (t, itRe) && targetsIn (rest, cx.S).list.empty();
        const bool less = has (t, downRe) || has (t, L"\\b(narrow(er)?)\\b"), off = has (t, offRe) || has (t, L"\\bmono\\b");
        const auto want = percentIn (rest);
        if (tg.master && key == "wid")
        {
            const double v = want ? *want * 2 : off ? 0 : std::clamp (js::toNumber (js::get (cx.S, "mwid")) + (less ? -.25 : .25) * amt, 0.0, 2.0);
            r.act ({ { "do", "master" }, { "width", v } });
            r.say.add ("The whole mix is " + String (v < .05 ? "mono" : less ? "narrower" : "wider") + " now.");
            return true;
        }
        auto list = tg;
        bool lowsLeft = false;
        if (tg.master || nobody)
        {
            list = targetsIn ("everything", cx.S);
            if (! less && ! off) // (the kick and the bass stay dry)
                lowsLeft = std::erase_if (list.list, [] (auto& c) { return juce::StringArray { "Kicks", "808s", "Bass" }.contains (catOf (c)); }) > 0;
            if (list.list.empty())
                return false;
        }
        const auto who = lowsLeft ? String ("everything but the kick and bass") : list.names();
        juce::Array<double> got;
        setAll (list, f.act, f.key, f.dflt, 0, 1, [&] (double v) { return want ? *want : off ? 0.0 : v + (less ? -f.step : f.step) * amt; }, got);
        const double v = got.isEmpty() ? 0 : got.getFirst();
        r.say.add (v <= 0 ? (nobody && ! off ? "Less " + String (f.name) + " everywhere." : "No " + String (f.name) + " on " + who + " any more.")
                          : String (less ? "Less " : want ? "Set the " : "More ") + f.name + " on " + who + (list.list.size() == 1 || want ? ": it's at " + pct (v) + "." : "."));
        return true;
    }

    // --- glide
    if (has (t, L"\\b(glid(e|es|ing)|slid(e|es|ing)|portamento)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool off = has (t, offRe) || has (t, L"\\b(don't|do not|stop)\\b");
        for (auto& c : tg.list)
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "glide", off ? 0 : 120 }, { "legato", true } });
        cx.about (tg);
        r.say.add (off ? "Notes on " + tg.names() + " no longer slide." : "Notes that touch or overlap on " + tg.names() + " slide into each other now. The Glide knob under the channel rack sets how long it takes.");
        return true;
    }

    // --- pan
    if (has (t, L"\\b(pan(ned|ning)?|to the (left|right|middle|cent(er|re))|hard (left|right)|(left|right) (side|ear|speaker)|cent(er|re)(ed)?)\\b"))
    {
        const auto tg = cx.resolve (replaced (t, L"\\b(pan|left|right|middle|cent(er|re))\\b", L" "), true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const auto want = percentIn (t);
        const bool left = has (t, L"\\bleft\\b"), right = has (t, L"\\bright\\b"), mid = ! left && ! right;
        const double v = mid ? 0 : (left ? -1 : 1) * (has (t, L"\\b(hard|full|fully|all the way|completely)\\b") ? 1.0 : want ? *want : std::min (1.0, .5 * amt));
        juce::Array<double> got;
        setAll (tg, "pan", "pan", 0, -1, 1, [v] (double) { return v; }, got);
        r.say.add ("Panned " + tg.names() + (mid ? String (" to the middle.") : " " + pct (std::abs (v)) + " " + (left ? "left." : "right.")));
        return true;
    }

    // --- pitch
    if (has (t, L"\\b(octaves?|semi.?tones?|transpose|tune|pitch(ed)?|half ?steps?)\\b") && ! has (t, L"\\b(auto.?tune|tuned? to|pitch correct|bend)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const auto n = match (t, L"(\\d+) ?(octave|semi|half|st\\b)");
        const bool oct = has (t, L"\\boctaves?\\b"), down = has (t, L"\\b(down|lower|deeper|below|minus|drop)\\b") || has (t, L"-\\d");
        const double by = (n.isEmpty() ? 1 : std::min (24, n[1].getIntValue())) * (oct ? 12 : 1) * (down ? -1 : 1);
        juce::Array<double> got;
        setAll (tg, "tune", "tune", 0, -24, 24, [by] (double v) { return v + by; }, got);
        r.say.add ("Tuned " + tg.names() + " " + (oct ? String (std::abs (by) / 12, 0) + " octave" + (std::abs (by) > 12 ? "s" : "") : String (std::abs (by), 0) + " semitone" + (std::abs (by) > 1 ? "s" : ""))
                   + (down ? " down." : " up."));
        return true;
    }

    // --- EQ and tone
    const bool bassBand = has (t, L"\\b(more|less|add|boost|cut|some) (low |deep )?bass (in|to|on|from|for)\\b");
    if (eqWords || bassBand)
    {
        struct Band
        {
            const wchar_t* re;
            const char* band;
            int index;
            double by; // 0: as the words say
            const char* say;
        };
        static const std::vector<Band> bands {
            { L"\\b(muddy|mud|boomy)\\b", "low", 0, -4, "Took some low end out of " },
            { L"\\b(boxy|nasal|honky)\\b", "mid", 1, -3, "Took some mids out of " },
            { L"\\b(harsh|shrill|tinny|sibilan(t|ce))\\b", "high", 2, -4, "Took the edge off the highs of " },
            { L"\\b(thin|fat(ter)?|thick(er)?|full(er)?)\\b", "low", 0, 3, "Added low end to " },
            { L"\\b(crisp(er)?|sparkle|air|airy)\\b", "high", 2, 3, "Added highs to " },
            { L"\\b(low ?end|lows|low (freq|frequenc)|bass (in|to|on|from|for))\\b", "low", 0, 0, "the low end of " },
            { L"\\b(mids?|mid.?range)\\b", "mid", 1, 0, "the mids of " },
            { L"\\b(highs|treble|top ?end)\\b", "high", 2, 0, "the highs of " },
        };
        for (auto& b : bands)
        {
            if (! has (t, b.re))
                continue;
            const auto rest = replaced (replaced (t, b.re, L" "), L"\\b(bass (in|to|on|from|for)|low ?end)\\b", L" ");
            auto tg = cx.instead ? *cx.instead : targetsIn (rest, cx.S);
            if (! tg.any() && tg.missing.isEmpty())
                tg = cx.resolve (rest, true);
            if (! tg.any())
                return tg.missing.isNotEmpty() && noSuch (tg);
            if (tg.master)
                tg = targetsIn ("everything", cx.S);
            const bool less = has (t, downRe) || has (t, offRe);
            const double by = (juce::exactlyEqual (b.by, 0.0) ? (less ? -3.0 : 3.0) : b.by) * amt;
            for (auto& c : tg.list)
            {
                const auto e = js::get (c, "eq");
                const double was = e.getArray() != nullptr && b.index < e.size() ? js::toNumber (e[b.index]) : 0;
                r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "eq", obj ({ { b.band, std::clamp (was + by, -12.0, 12.0) } }) } });
            }
            cx.about (tg);
            r.say.add (juce::exactlyEqual (b.by, 0.0) ? String (less ? "Turned down " : "Turned up ") + b.say + tg.names() + " by " + String (std::abs (by), 1) + " dB."
                                                      : b.say + tg.names() + " (" + String (std::abs (by), 1) + " dB on its EQ).");
            return true;
        }
    }
    if (has (t, L"\\b(dark(er)?|bright(er)?|dull(er)?|muffled|mellow(er)?|sharper)\\b") && ! has (t, L"\\b(beat|chords?|melody|progression|bass ?line|pattern|song|something)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool dark = has (t, L"\\b(dark(er)?|dull(er)?|mellow(er)?)\\b") != has (t, L"\\b(too|less|not so)\\b");
        juce::Array<double> got;
        setAll (tg, "tone", "tone", .6, 0, 1, [&] (double v) { return v + (dark ? -.18 : .18) * amt; }, got);
        r.say.add ("Made " + tg.names() + (dark ? " darker" : " brighter") + " with the Tone knob.");
        return true;
    }

    if (has (t, L"\\b(punch(y|ier)?|snapp(y|ier)|hits? (hard(er)?|weak(ly)?)|weak|knocks?|slaps?)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        juce::Array<double> got;
        setAll (tg, "drive", "drv", 0, 0, 1, [&] (double v) { return v + .15 * amt; }, got);
        setAll (tg, "release", "rel", 1.0 / 3, 0, 1, [&] (double v) { return v - .1 * amt; }, got);
        setAll (tg, "vol", "vol", .8, 0, 1, [&] (double v) { return v + .06 * amt; }, got);
        r.say.add ("Made " + tg.names() + " punchier: more drive, a shorter tail and a little more volume.");
        return true;
    }
    // --- shape
    if (has (t, L"\\b(short(er)?|longer|sustain(ed)?|tight(er)?|soft(er)? attack|slow(er)? attack|fade in slower|release|ring out)\\b")
        && ! has (t, L"\\b(song|pattern|loop|bars?|clip|notes?)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        juce::Array<double> got;
        if (has (t, L"\\battack\\b"))
        {
            setAll (tg, "attack", "att", 0, 0, 1, [&] (double v) { return v + .25 * amt; }, got);
            r.say.add ("Notes on " + tg.names() + " fade in more softly.");
        }
        else
        {
            const bool longer = has (t, L"\\b(longer|sustain(ed)?|ring out|more release)\\b");
            setAll (tg, "release", "rel", 1.0 / 3, 0, 1, [&] (double v) { return v + (longer ? .2 : -.15) * amt; }, got);
            r.say.add (longer ? "Notes on " + tg.names() + " ring longer." : "Made " + tg.names() + " shorter and tighter.");
        }
        return true;
    }

    // --- loudness (last: "turn up the reverb" is above)
    const bool loud = has (t, L"\\b(loud(er)?|quiet(er)?|soft(er)?|volume|level|gain|turn(ed)? .*\\b(up|down)|turn (up|down)|too (loud|quiet|soft|low|high)|can'?t hear|cannot hear|can barely hear|buried|drowned|crank|overpowering|(bring|pull|push|move) .*\\b(up|down|back|forward|out))\\b");
    // "the hats at 50%"
    const bool level = percentIn (t).has_value() && besidesNames (replaced (t, L"\\d+(\\.\\d+)? ?(%|percent)|\\b(at|set|put|half|max|full)\\b", L" "), cx.S).isEmpty();
    const bool moreOf = has (t, L"^(more|less|boost|lower|raise|reduce)\\b") && besidesNames (replaced (t, L"^\\w+|\\b(a (little )?(bit|lot|touch)|much|slightly|\\d+ ?(%|percent)?)\\b", L" "), cx.S).isEmpty();
    if (loud || moreOf || level)
    {
        auto tg = cx.resolve (t, false);
        if (loud && ! cx.instead && cx.last.empty() && tg.missing.isEmpty() && targetsIn (t, cx.S).list.empty())
        {
            tg.list.clear(); // "louder", "turn it down"
            tg.master = true;
        }
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool down = has (t, L"\\b(too (loud|high|much)|overpowering)\\b") || (has (t, L"\\b(quiet(er)?|soft(er)?|down|lower|less|reduce|decrease|back)\\b") && ! has (t, L"\\btoo (quiet|soft|low)\\b"));
        const auto want = percentIn (t);
        if (tg.master || (tg.all && want))
        {
            const double was = cx.now.count ("master") != 0 ? cx.now["master"] : js::toNumber (js::get (cx.S, "master"));
            const double v = std::clamp (want ? *want : was + (down ? -.12 : .12) * amt, 0.0, 1.2);
            cx.now["master"] = v;
            r.act ({ { "do", "master" }, { "vol", v } });
            r.say.add ("The whole song is " + String (want ? "at " + pct (v) : down ? "quieter (" + pct (v) + ")" : "louder (" + pct (v) + ")") + ". That's the Master volume.");
            return true;
        }
        juce::Array<double> got;
        setAll (tg, "vol", "vol", .8, 0, 1, [&] (double v) { return want ? *want : v + (down ? -.12 : .12) * amt; }, got);
        const double v = got.isEmpty() ? 0 : got.getFirst();
        r.say.add (want ? "Set the volume of " + tg.names() + " to " + pct (v) + "."
                        : "Turned " + tg.names() + (down ? " down" : " up") + (tg.list.size() == 1 ? " to " + pct (v) + "." : "."));
        if (! want && ! down && v >= 1 && tg.list.size() == 1)
            r.say.add ("That's as loud as the channel goes; turn the others down if it still doesn't stand out.");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// "kick on every beat", "snare on 2 and 4", "hats on the offbeats", "hat roll at the end"
std::optional<std::pair<String, String>> stepsIn (const String& t)
{
    const auto fill = [] (std::function<bool (int)> f)
    {
        String s;
        for (int i = 0; i < 16; ++i)
            s << (f (i) ? "x" : "-");
        return s;
    };
    if (has (t, L"\\bevery (other|second|2nd) beat\\b"))
        return std::pair { fill ([] (int i) { return i % 8 == 0; }), String ("on every other beat") };
    if (has (t, L"\\b((on )?(every|each) beats?|on the beat|(four|4) (on|to) the floor|quarter ?notes?|(1/4|4th) ?notes?|quarters)\\b"))
        return std::pair { fill ([] (int i) { return i % 4 == 0; }), String ("on every beat") };
    if (has (t, L"\\b(off.?beats?|up.?beats?|in between the beats)\\b"))
        return std::pair { fill ([] (int i) { return i % 4 == 2; }), String ("on the offbeats") };
    if (has (t, L"\\b(at|on) the (very )?(start|beginning)\\b|\\bon the (downbeat|one|first beat)\\b") && ! has (t, L"\\b(song|playlist)\\b"))
        return std::pair { fill ([] (int i) { return i == 0; }), String ("on the first beat") };
    if (has (t, L"\\bback.?beats?\\b"))
        return std::pair { fill ([] (int i) { return i == 4 || i == 12; }), String ("on beats 2 and 4") };
    if (has (t, L"\\b(every (other|second|2nd) step|8th ?(notes?)?|eighth ?(notes?)?|eighths|1/8)\\b"))
        return std::pair { fill ([] (int i) { return i % 2 == 0; }), String ("on every other step") };
    if (has (t, L"\\b(every (single )?step|(all|each) (the )?steps?|16th ?(notes?)?|sixteenth ?(notes?)?|sixteenths|1/16)\\b"))
        return std::pair { fill ([] (int) { return true; }), String ("on every step") };
    if (const auto m = match (t, L"\\bevery (\\d+)(st|nd|rd|th)? steps?\\b"); ! m.isEmpty() && m[1].getIntValue() > 0)
        return std::pair { fill ([n = m[1].getIntValue()] (int i) { return i % n == 0; }), "every " + m[1] + " steps" };
    if (has (t, L"\\brolls?\\b") && has (t, L"\\bhats?\\b"))
        return std::pair { String ("x-x-x-xxx-x-xxxx"), String ("in a rolling pattern") };
    if (const auto m = match (t, L"\\b(?:on|at|to)\\s+(?:the\\s+)?(beats?|steps?|counts?)?\\s*((?:\\d+(?:st|nd|rd|th)?(?:\\s*(?:,|and|&|\\+)?\\s*)?)+)\\s*(beats?|steps?|counts?)?"); ! m.isEmpty())
    {
        std::set<int> n;
        juce::StringArray said;
        const std::wstring w (m[2].toWideCharPointer());
        for (auto it = std::wsregex_iterator (w.begin(), w.end(), compiled (L"\\d+")); it != std::wsregex_iterator(); ++it)
        {
            n.insert (std::stoi (it->str()));
            said.add (String (it->str().c_str()));
        }
        const bool steps = m[1].startsWith ("step") || m[3].startsWith ("step") || *n.rbegin() > 4;
        if (*n.begin() < 1 || *n.rbegin() > 16)
            return std::nullopt;
        const auto last = said[said.size() - 1];
        said.remove (said.size() - 1);
        return std::pair { fill ([&] (int i) { return steps ? n.count (i + 1) != 0 : i % 4 == 0 && n.count (i / 4 + 1) != 0; }),
                           String (steps ? "on step" : "on beat") + (said.isEmpty() ? " " + last : "s " + said.joinIntoString (", ") + " and " + last) };
    }
    return std::nullopt;
}

bool stepsCommand (const String& t, Context& cx, Reply& r)
{
    const auto st = stepsIn (t);
    if (! st)
        return false;
    // the drum: named, or "it"; one the project hasn't got is added
    const auto rest = replaced (t, L"\\b(four|4) (on|to) the floor\\b", L" ");
    auto tg = cx.resolve (rest, false);
    if (! tg.any() && tg.missing.isEmpty() && has (t, L"\\bthe floor\\b"))
    {
        tg = targetsIn ("kick", cx.S);
        if (! tg.any())
            tg.missing = "kick";
    }
    if (tg.master || tg.all || tg.drums || (tg.list.empty() && tg.missing.isEmpty()))
        return false;
    const int len = std::max (16, static_cast<int> (js::toNumber (js::get (model::curPat (cx.S), "len"))));
    const auto steps = String::repeatedString (st->first, (len + 15) / 16).substring (0, len);
    juce::StringArray names;
    if (tg.list.empty())
    {
        r.act ({ { "do", "steps" }, { "channel", tg.missing }, { "steps", steps } });
        names.add (soundNameOf (tg.missing));
    }
    for (auto& c : tg.list)
    {
        r.act ({ { "do", "steps" }, { "channel", idOf (c) }, { "steps", steps } });
        names.add (nameOf (c));
    }
    r.act ({ { "do", "open" }, { "window", "rack" } });
    cx.about (tg);
    r.say.add ("The " + names.joinIntoString (" and the ") + (names.size() > 1 ? " hit " : " hits ") + st->second + " in this pattern now.");
    return true;
}

// ---------------------------------------------------------------------------
std::optional<int> keyOf (const String& note, const String& accidental)
{
    const auto k = model::keyIndex (note.toUpperCase());
    if (! k)
        return std::nullopt;
    const auto a = accidental.toLowerCase();
    return (*k + (a == "#" || a == "sharp" ? 1 : a == "b" || a == "flat" ? -1 : 0) + 12) % 12;
}
constexpr auto scaleWords = L"(harmonic minor|major pentatonic|minor pentatonic|pentatonic|major|minor|maj|min|dorian|phrygian|mixolydian)";
String scaleNamed (const String& w)
{
    const auto s = w.toLowerCase();
    return s == "maj" ? "major" : s == "min" || s == "m" ? "minor" : s == "pentatonic" ? "minor pentatonic" : s;
}

bool projectCommand (const String& t, const String& raw, Context& cx, Reply& r)
{
    const auto& S = cx.S;
    // --- tempo
    if (! has (t, L"\\b(make|write|create|give|generate)\\b.*\\b(beat|drums?|groove|chords?|melody|bass|pattern|song|loop)\\b"))
    {
        const double was = js::toNumber (js::get (S, "bpm"));
        auto m = match (t, L"\\b(?:tempo|bpm|speed)\\b\\D{0,12}(\\d{2,3}(?:\\.\\d+)?)");
        if (m.isEmpty())
            m = match (t, L"(\\d{2,3}(?:\\.\\d+)?) ?(?:bpm|beats per minute)");
        double to = 0;
        const bool speedWords = has (t, L"\\b(tempo|bpm|speed|faster|slower|slow(er)? (it |this |the song |the beat )?down|double.?time|half.?time)\\b");
        if (! m.isEmpty() && ! has (t, L"\\b(by|up|down) \\d"))
            to = m[1].getDoubleValue();
        else if (speedWords && ! has (t, L"\\b(attack|release|glide|knob)\\b"))
        {
            const auto by = match (t, L"\\b(?:by|up|down) (\\d+)");
            const double d = by.isEmpty() ? 10 * amountOf (t) : by[1].getDoubleValue();
            if (has (t, L"\\bdouble\\b"))
                to = was * 2;
            else if (has (t, L"\\bhalf\\b"))
                to = was / 2;
            else if (has (t, L"\\b(slower|slow|down|lower|decrease|reduce)\\b"))
                to = was - d;
            else if (has (t, L"\\b(faster|speed (it |this |the song |the beat |things )?up|up|higher|increase|raise)\\b"))
                to = was + d;
        }
        else if (has (t, L"\\btoo (slow|fast)\\b"))
            to = was + (has (t, L"\\btoo slow\\b") ? 10 : -10) * (has (t, L"\\b(way|much|far)\\b") ? 2 : 1);
        if (to > 0)
        {
            if (to < 40 || to > 240)
            {
                r.say.add ("The tempo can be anything from 40 to 240 BPM.");
                return true;
            }
            r.act ({ { "do", "tempo" }, { "bpm", to } });
            r.say.add ("Tempo set to " + String (to, juce::exactlyEqual (to, std::round (to)) ? 0 : 1) + " BPM.");
            return true;
        }
    }
    // --- key and scale
    if ((has (t, L"\\b(key|scale)\\b") && ! has (t, L"\\b(keyboard|keys)\\b")) || has (t, (std::wstring (L"^(change to |switch to |in |use )?[a-g]\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"$").c_str()))
    {
        if (has (t, L"\\b(off|remove|no|clear|turn off|hide)\\b"))
        {
            r.act ({ { "do", "scale" }, { "scale", "off" } });
            r.say.add ("The piano roll shows every note the same again.");
            return true;
        }
        const auto m = match (t, (std::wstring (L"\\b([a-g])\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"\\b").c_str());
        const auto only = match (t, (std::wstring (L"\\b") + scaleWords + L"\\b").c_str());
        const auto noteOnly = match (raw, L"\\b(?:to|of|in|is|=)\\s+([A-Ga-g])\\s?(#|sharp|b|flat)?\\s*$");
        const auto sc = js::get (S, "scale").toString();
        if (! m.isEmpty() || ! only.isEmpty() || ! noteOnly.isEmpty())
        {
            const auto k = ! m.isEmpty() ? keyOf (m[1], m[2]) : ! noteOnly.isEmpty() ? keyOf (noteOnly[1], noteOnly[2]) : std::optional<int> (static_cast<int> (js::toNumber (js::get (S, "key"))) % 12);
            const auto scale = ! m.isEmpty() ? scaleNamed (m[3]) : ! only.isEmpty() ? scaleNamed (only[1]) : sc == "off" || sc.isEmpty() ? String ("minor") : sc;
            const auto key = model::noteNames()[static_cast<size_t> (k.value_or (0))];
            r.act ({ { "do", "scale" }, { "key", key }, { "scale", scale } });
            r.say.add ("The song's key is " + key + " " + scale + " now: its notes are lit in the piano roll, and what I write uses it.");
            return true;
        }
    }
    // --- swing
    if (has (t, L"\\b(swing|swung|shuffle|bounce|bouncier|groovier|straight (timing|feel|beat|time)|play straight)\\b") && ! has (t, L"\\b(beat|bass|melody|chords?)\\b.*\\b(with|and)\\b") && ! has (t, L"\\b(make|write|give).*\\b(beat|groove|bass ?line)\\b"))
    {
        const double was = js::toNumber (js::get (S, "swing"));
        const auto want = percentIn (t);
        const bool off = has (t, offRe) || has (t, L"\\bstraight\\b"), less = has (t, downRe);
        const double v = std::clamp (want ? *want * .6 : off ? 0.0 : was + (less ? -.12 : .15) * amountOf (t), 0.0, .6);
        r.act ({ { "do", "swing" }, { "amount", v } });
        r.say.add (v <= 0 ? "Swing is off: every step is right on the grid." : "Swing is at " + pct (v / .6) + ". Press Space to feel it.");
        return true;
    }
    // --- the feel
    if (const auto m = match (t, L"\\b(humani[sz]e|more human|less robotic|loosen|looser|laid.?back|drunk|rushed|quanti[sz]e)\\b"); ! m.isEmpty())
    {
        const bool grid = m[1].startsWith ("quanti"), laid = m[1].startsWith ("laid"), rush = m[1] == "rushed";
        if (grid)
            r.act ({ { "do", "groove" }, { "type", "none" } });
        else
            r.act ({ { "do", "groove" }, { "type", laid ? "laid" : rush ? "push" : "drunk" }, { "amount", std::min (1.0, .4 * amountOf (t)) } });
        r.say.add (grid ? "The groove is off: this pattern plays exactly on its steps. Notes played off the grid can be quantized under Tools in the piano roll (F7)."
                        : laid ? "This pattern plays a touch behind the beat now." : rush ? "This pattern pushes ahead of the beat now." : "This pattern plays a little loosely now, like a person would. Its Groove in the channel rack sets how much.");
        return true;
    }
    if (has (t, L"\\b(hard(er)?|heav(y|ier)|aggressive|energetic|energy|hype|hit(s)? harder|intense|epic)\\b") && has (t, L"^(make|give|more|add|turn)\\b") && has (t, L"\\b(it|this|that|beat|drums?|song|track|energy|energetic|aggressive|intense)\\b")
        && ! has (t, L"\\b(an?|new|me an?|another) .*(beat|song|track|melody|drums)\\b"))
    {
        const auto drums = targetsIn ("drums", S);
        if (! drums.list.empty())
        {
            for (auto& c : drums.list)
                r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "drive", std::min (1.0, cx.value (c, "drv", 0) + .15) }, { "vol", std::min (1.0, cx.value (c, "vol", .8) + .06) } });
            const double bpm = std::min (200.0, js::toNumber (js::get (S, "bpm")) + 4);
            r.act ({ { "do", "tempo" }, { "bpm", bpm } });
            r.say.add ("Gave the drums some drive and volume, and the song 4 BPM more. If you want more still, say \"distort the bass\" or \"add a crash on 1\".");
            return true;
        }
    }
    // --- a layer: another sound playing the same notes
    if (has (t, L"\\b(layer|double|thicken)\\b") && ! has (t, L"\\b(tempo|speed|length|pattern|bpm|time)\\b"))
    {
        const auto m = match (t, L"^(?:.*?\\b(?:layer|double|thicken)\\b)\\s*(?:up )?(?:on |to |for )?(.*?)\\s*(?:\\b(?:with|using|over|under)\\b\\s*(?:an? |the |some )?(.*))?$");
        const int octave = has (t, L"\\b(octave (up|higher|above)|higher octave|up an octave)\\b") ? 1 : has (t, L"\\b(octave (down|lower|below)|lower octave|down an octave)\\b") ? -1 : 0;
        const auto strip = [] (const String& s) { return replaced (s, L"\\b(an? |one )?(octave (up|down|higher|lower|above|below)|(higher|lower) octave|up|down)\\b", L" ").trim(); };
        const auto what = m.isEmpty() ? String() : strip (m[1]), with = m.isEmpty() ? String() : strip (m[2]);
        auto tg = cx.resolve (what.isEmpty() ? String ("it") : what, true);
        if (! tg.any() && tg.missing.isNotEmpty())
        {
            r.say.add ("There is no " + tg.missing + " in this project to layer. Add one first, or name another channel.");
            return true;
        }
        const auto sound = with.isEmpty() ? String() : model::findSound (with);
        if (with.isNotEmpty() && sound.isEmpty())
        {
            r.say.add ("I don't have a sound like \"" + with + "\". Try \"layer the lead with strings\", or leave out the sound and I'll pick one.");
            return true;
        }
        int n = 0;
        for (auto& c : tg.list)
            if (const auto type = js::get (c, "type").toString(); n < 3 && type != "vocal" && type != "audio")
            {
                r.act ({ { "do", "layer" }, { "channel", idOf (c) }, { "sound", sound.isNotEmpty() ? sound : model::layerFor (type) }, { "octave", octave } });
                ++n;
            }
        if (n == 0)
            r.say.add ("Which channel should I layer? Say, for example, \"layer the lead with strings\".");
        else
            r.say.add ("Added a second, quieter sound that plays the same notes" + String (octave > 0 ? " an octave up" : octave < 0 ? " an octave down" : "") + ". Turn it up or down with its volume knob until the two sound like one.");
        return true;
    }
    // --- fuller, and a polish: what usually helps, done in one go
    if (has (t, L"^(make|get|let)\\b.*\\b(fuller|bigger|thicker|richer|wider|less (thin|empty|bare)|more full|huge|massive)\\b") && ! targetsIn (t, S).any())
    {
        juce::StringArray wide;
        juce::var most;
        int notes = 0;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (juce::StringArray { "Leads", "Pads", "Keys", "Plucks", "Mallets & Bells", "Strings & Brass", "Chords & Stabs", "Vox" }.contains (catOf (c)))
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "width", std::max (.45, cx.value (c, "wid", 0)) }, { "reverb", std::max (.22, cx.value (c, "rev", 0)) } });
                    wide.add (nameOf (c));
                    const int n = js::get (js::get (js::get (model::curPat (S), "data"), idOf (c).toRawUTF8()), "notes").size();
                    if (n > notes)
                    {
                        notes = n;
                        most = c;
                    }
                }
        if (wide.isEmpty())
        {
            r.say.add ("There is no melody or chord sound in here yet to make bigger. Try \"add chords in A minor\", then ask again.");
            return true;
        }
        if (js::truthy (most))
            r.act ({ { "do", "layer" }, { "channel", idOf (most) }, { "sound", model::layerFor (js::get (most, "type").toString()) } });
        r.say.add ("Widened " + wide.joinIntoString (", ") + " with a little more reverb" + (js::truthy (most) ? ", and layered " + nameOf (most) + " with a second sound" : String()) + ". The kick and the bass stay in the middle, where they are strongest. Say \"undo\" if you liked it better before.");
        return true;
    }
    if ((has (t, L"\\b(sounds?|be|it|this|beat|song|track|mix) (sound )?(better|nicer|good|professional|pro|cleaner|clean|polished|finished|cool(er)?)\\b") && has (t, L"^(make|get|fix|improve)\\b"))
        || has (t, L"^(polish|clean up|master|mix|improve|fix)( (it|this|that|up|my|the|beat|song|track|mix|whole|thing))*$"))
    {
        juce::StringArray lows, mids, drums;
        const Cats melodic { "Leads", "Pads", "Keys", "Plucks", "Mallets & Bells", "Strings & Brass", "Chords & Stabs", "Vox" };
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
            {
                const auto cat = catOf (c);
                const auto eq = js::get (c, "eq");
                if (melodic.contains (cat))
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "eq", js::obj ({ { "low", std::min (-7.0, js::toNumber (eq[0])) } }) }, { "reverb", std::clamp (cx.value (c, "rev", 0), .15, .5) },
                             { "width", std::max (cat == "Pads" ? .5 : .25, cx.value (c, "wid", 0)) } });
                    mids.add (nameOf (c));
                }
                else if (cat == "808s" || cat == "Bass" || cat == "Kicks")
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "reverb", 0 }, { "width", 0 }, { "pan", 0 } });
                    lows.add (nameOf (c));
                }
                else if (cat == "Hats" || cat == "Open Hats" || cat == "Percussion")
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "eq", js::obj ({ { "low", std::min (-8.0, js::toNumber (eq[0])) } }) }, { "vol", std::min (.6, cx.value (c, "vol", .8)) } });
                    drums.add (nameOf (c));
                }
            }
        const auto clip = js::get (js::get (S, "clip"), "mode").toString();
        if (clip != "soft" && clip != "hard")
            r.act ({ { "do", "master" }, { "clip", "soft" }, { "clipDrive", .25 } });
        String list;
        if (! mids.isEmpty())
            list << "\n- Took the low end out of " << mids.joinIntoString (", ") << " and gave it some space";
        if (! lows.isEmpty())
            list << "\n- Kept " << lows.joinIntoString (", ") << " dry and in the middle";
        if (! drums.isEmpty())
            list << "\n- Kept " << drums.joinIntoString (", ") << " light, so nothing hisses over the rest";
        list << "\n- The master has a soft clipper, so peaks don't crackle";
        r.say.add ("I can't hear it, but this is what usually helps:" + list + "\n\nPress Space to compare, and say \"undo\" if you liked it better before. If something still bothers you, name it: \"the bass is too loud\", \"the pad sounds muddy\".");
        return true;
    }
    // --- the metronome
    if (has (t, L"\\b(metronome|click track|the click)\\b") && (has (t, L"\\b(on|off|start|stop|enable|disable|no|mute)\\b")))
    {
        const bool on = ! has (t, L"\\b(off|stop|disable|no|mute)\\b");
        r.act ({ { "do", "metronome" }, { "on", on } });
        r.say.add (on ? "The metronome is on." : "The metronome is off.");
        return true;
    }
    // --- undo
    if (const auto m = match (t, L"^(undo|redo|go back|revert|never ?mind|take (that|it) back|undo (that|it|this)|i don'?t like (it|that|this))\\b"); ! m.isEmpty())
    {
        const bool redo = t.startsWith ("redo");
        r.act ({ { "do", redo ? "redo" : "undo" } });
        r.say.add (redo ? "Done again." : "Took back the last change (Ctrl+Z). Say \"redo\" to get it back.");
        return true;
    }
    // --- looping
    if (has (t, L"\\bloop\\b") && ! has (t, L"\\b(make|write|give|drum|sample)\\b"))
    {
        if (has (t, offRe) || has (t, L"\\bunloop\\b"))
        {
            r.act ({ { "do", "loop" }, { "off", true } });
            r.say.add ("The loop is gone: the song plays to its end.");
            return true;
        }
        const auto m = match (t, L"(?:bars?|from)\\s*(?:bars?\\s*)?(\\d+)(?:\\s*(?:to|-|until|till|through|and)\\s*(?:bars?\\s*)?(\\d+))?");
        if (! m.isEmpty())
        {
            const int a = std::max (1, m[1].getIntValue()), b = m[2].isEmpty() ? a : std::max (a, m[2].getIntValue());
            r.act ({ { "do", "loop" }, { "from", a }, { "to", b + 1 } });
            r.act ({ { "do", "mode" }, { "value", "song" } });
            r.act ({ { "do", "open" }, { "window", "list" } });
            r.say.add (a == b ? "Song mode loops bar " + String (a) + " now." : "Song mode loops bars " + String (a) + " to " + String (b) + " now.");
            return true;
        }
    }
    // --- song and pattern mode, play, stop
    if (const auto m = match (t, L"\\b(song|pattern) mode\\b"); ! m.isEmpty())
    {
        r.act ({ { "do", "mode" }, { "value", m[1].toLowerCase() } });
        r.say.add (m[1].equalsIgnoreCase ("song") ? "Song mode: Play follows the playlist." : "Pattern mode: Play repeats the pattern you're on.");
        return true;
    }
    if (const auto m = match (t, L"^(?:go to|jump to|play from|start (?:from|at)|skip to|move to) (?:the )?(?:bar (\\d+)|(beginning|start))\\b"); ! m.isEmpty())
    {
        const int bar = std::max (1, m[1].getIntValue());
        r.act ({ { "do", "startAt" }, { "bar", bar } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        if (t.startsWith ("play") || t.startsWith ("start"))
            r.act ({ { "do", "play" } });
        r.say.add ("The song plays from bar " + String (bar) + " now. You can also drag the line in the playlist.");
        return true;
    }
    if (! has (t, L"^play (me )?(an?|some)\\b") && has (t, L"^(play|start|resume|hit play|press play|let me hear|listen)\\b") && ! has (t, L"\\b(on every|on the|on beat|piano roll|recording|marker)\\b"))
    {
        if (has (t, L"\\b(song|arrangement|whole thing|everything|track)\\b"))
            r.act ({ { "do", "mode" }, { "value", "song" } });
        else if (has (t, L"\\b(pattern|beat|loop)\\b"))
            r.act ({ { "do", "mode" }, { "value", "pattern" } });
        r.act ({ { "do", "play" } });
        r.say.add ("Playing. Space stops it.");
        return true;
    }
    if (has (t, L"^(stop|pause|halt|shut up|silence|be quiet|quiet)( (it|playing|the (song|music|beat|track|playback)|playback|music|this|now))?$"))
    {
        r.act ({ { "do", "stop" } });
        r.say.add ("Stopped.");
        return true;
    }
    // --- the end and start of the song
    if (const auto m = match (t, L"\\bfade\\W?(in|out)\\b"); ! m.isEmpty() && ! has (t, L"\\b(sample|clip|sampler)\\b"))
    {
        const bool out = m[1].equalsIgnoreCase ("out");
        const auto [lo, hi] = model::paramRange ("master");
        const double full = std::clamp ((js::toNumber (js::get (S, "master")) - lo) / (hi - lo), 0.0, 1.0), bars = model::songLen (S) / 16;
        juce::Array<juce::var> pts;
        if (out)
        {
            pts.add (juce::Array<juce::var> { std::max (1.0, bars - 3), full });
            pts.add (juce::Array<juce::var> { bars + 1, 0.0 });
        }
        else
        {
            pts.add (juce::Array<juce::var> { 1, 0.0 });
            pts.add (juce::Array<juce::var> { std::min (5.0, bars + 1), full });
        }
        r.act ({ { "do", "automate" }, { "channel", "master" }, { "points", pts } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        r.say.add (String ("The song fades ") + (out ? "out over its last four bars" : "in over its first four bars") + ": an automation lane for the master volume, at the bottom of the playlist. Song mode plays it.");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
String trimmedName (String s)
{
    s = s.trim().unquoted().trimCharactersAtEnd (".!? ");
    return s.substring (0, 1).toUpperCase() + s.substring (1);
}

// channels, sounds and patterns: add, swap, rename, delete, clear, place
bool structureCommand (const String& t, const String& raw, Context& cx, Reply& r)
{
    const auto& S = cx.S;
    const auto noSound = [&] (const String& what)
    {
        r.say.add ("I couldn't find a sound like \"" + what.trim() + "\". Try a kind of instrument (piano, violin, flute, 808, pad, bell) or look through the browser on the left.");
        return true;
    };
    // --- open a window
    if (has (t, L"^(open|show|bring up|go to|switch to|launch|pull up)\\b"))
    {
        static const std::vector<std::tuple<const wchar_t*, const char*, const char*>> windows {
            { L"\\b(mixer|mixing window|faders?)\\b", "mix", "the mixer (F9)" }, { L"\\b(piano ?roll|note editor)\\b", "roll", "the piano roll (F7)" },
            { L"\\b(play ?list|arrange(ment|r)?|timeline)\\b", "list", "the playlist (F5)" }, { L"\\b(channel ?rack|rack|step sequencer|drum machine)\\b", "rack", "the channel rack (F6)" },
            { L"\\b(vocal ?studio|vocals?|recorder)\\b", "voc", "the vocal studio (F8)" }, { L"\\bside.?chain\\b", "sc", "the Sidechain window" },
            { L"\\bsampler\\b", "smp", "the sampler" }, { L"\\b(browser|sound library|library)\\b", "browser", "the browser on the left" }, { L"\\bexport\\b", "export", "the Export menu" } };
        for (auto& [re, w, say] : windows)
            if (has (t, re))
            {
                r.act ({ { "do", "open" }, { "window", w } });
                r.say.add ("Here is " + String (say) + ".");
                return true;
            }
    }
    // --- patterns
    if (const auto m = match (raw, L"^(?:(?:make|create|add|start|new|give me)\\s+)?(?:an?\\s+)?(?:new|another|empty|blank)\\s+(?:empty\\s+|blank\\s+)?pattern(?:\\s+(?:called|named)\\s+(.+))?$"); ! m.isEmpty())
    {
        if (m[1].isNotEmpty())
            r.act ({ { "do", "newPattern" }, { "name", trimmedName (m[1]) } });
        else
            r.act ({ { "do", "newPattern" } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("An empty pattern is ready in the channel rack. Click squares to add hits, or tell me what to put in it.");
        return true;
    }
    if (has (t, L"^(rename|call|name) ") && ! has (t, L"\\b(to|as|into|pattern)\\b")) // "name the lead Hook"
    {
        const auto w = juce::StringArray::fromTokens (raw, " ", "\"");
        for (int i = w.size() - 1; i > 1; --i)
        {
            const auto who = w.joinIntoString (" ", 1, i - 1);
            const auto tg = targetsIn (who, S);
            if (tg.list.size() != 1 || besidesNames (who, S).isNotEmpty())
                continue;
            const auto name = trimmedName (w.joinIntoString (" ", i));
            r.act ({ { "do", "rename" }, { "channel", idOf (tg.list.front()) }, { "to", name } });
            r.say.add ("It's called " + name + " now.");
            return true;
        }
    }
    if (const auto m = match (raw, L"^(?:rename|call|name)\\s+(.+?)\\s+(?:to|as|into)\\s+(.+)$"); ! m.isEmpty() || has (t, L"^(call|name|rename) (this|the|it|my|current)\\b"))
    {
        auto what = m[1], to = m[2];
        if (m.isEmpty())
        {
            const auto n = match (raw, L"^(?:call|name|rename)\\s+((?:this|the|my|current|it)(?:\\s+current)?(?:\\s+pattern)?)\\s+(.+)$");
            what = n[1];
            to = n[2];
        }
        const auto name = trimmedName (to);
        if (name.isEmpty())
            return false;
        const auto tg = has (what, L"\\bpattern\\b") ? Targets() : targetsIn (what, S);
        if (tg.list.size() == 1)
            r.act ({ { "do", "rename" }, { "channel", idOf (tg.list.front()) }, { "to", name } });
        else if (const auto p = model::findPat (S, what.replace ("the ", "", true).replace ("pattern", "", true).trim()); js::truthy (p) && ! has (what, L"\\b(this|current|it)\\b"))
            r.act ({ { "do", "rename" }, { "pattern", js::get (p, "id") }, { "to", name } });
        else if (has (what, L"\\b(pattern|this|it)\\b"))
            r.act ({ { "do", "rename" }, { "pattern", js::get (model::curPat (S), "id") }, { "to", name } });
        else
            return false;
        r.say.add ("It's called " + name + " now.");
        return true;
    }
    const auto numbered = [&] (const String& text) // "pattern 2"
    {
        const auto n = match (text, L"\\bpattern (\\d+)\\b");
        const auto* pats = js::get (S, "patterns").getArray();
        return ! n.isEmpty() && pats != nullptr && n[1].getIntValue() >= 1 && n[1].getIntValue() <= pats->size() ? (*pats)[n[1].getIntValue() - 1] : juce::var();
    };
    if (has (t, L"^(copy|duplicate|clone|repeat|delete|remove|get rid of)\\b") && has (t, L"\\bpattern\\b") && ! has (t, L"\\b(from|in|on|to) (the|this|my) pattern\\b"))
    {
        const auto named = model::findPat (S, replaced (raw, L"^\\w+ (rid of )?|\\b(the|this|my|current|pattern)\\b", L" ").trim());
        const auto n = numbered (t);
        const auto p = js::truthy (named) && ! has (t, L"\\b(this|current|it)\\b") ? named : js::truthy (n) ? n : model::curPat (S);
        const auto name = js::get (p, "name").toString();
        const bool copy = has (t, L"^(copy|duplicate|clone|repeat)");
        if (! copy && js::get (S, "patterns").size() < 2)
        {
            r.say.add ("It's the only pattern, and a project needs one. Say \"clear the pattern\" to empty it.");
            return true;
        }
        r.act ({ { "do", copy ? "copyPattern" : "deletePattern" }, { "pattern", js::get (p, "id") } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add (copy ? "You're on a copy of " + name + " now, so you can change it without touching the first one." : "Deleted the pattern " + name + " and its clips in the playlist. Undo under this message brings it back.");
        return true;
    }
    if ((has (t, L"\\bpattern\\b") || cx.last.empty()) && has (t, L"^(make|set|change|extend|shorten|double|halve|turn)\\b") && has (t, L"\\b(pattern|it|this|loop)\\b") && has (t, L"\\b(longer|shorter|length|long|bars?|extend|shorten|double|halve|steps)\\b")
        && ! has (t, L"\\b(tempo|bpm|speed|time|chords?|melody|beat|song)\\b"))
    {
        const double was = js::toNumber (js::get (model::curPat (S), "len"));
        const auto bars = match (t, L"(\\d+) ?bars?"), steps = match (t, L"\\b(16|32|64)\\b");
        const bool shorter = has (t, L"\\b(shorter|shorten|halve)\\b");
        const double len = std::clamp (! bars.isEmpty() ? bars[1].getDoubleValue() * 16 : ! steps.isEmpty() ? steps[1].getDoubleValue() : shorter ? was / 2 : was * 2, 16.0, 64.0);
        r.act ({ { "do", "patternLength" }, { "length", len } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add (juce::exactlyEqual (len, was) ? "This pattern is already " + String (was / 16, 0) + (was > 16 ? " bars long, and a pattern can have up to 4." : " bar long, the shortest a pattern can be.")
                                                 : js::get (model::curPat (S), "name").toString() + " is " + String (std::ceil (len / 16), 0) + (len > 16 ? " bars" : " bar") + " long now" + (len > was ? ", with what was in it repeated." : "."));
        return true;
    }
    if (has (t, L"^(delete|remove|clear|reset|erase|wipe) (everything|it all|all|the (whole )?(project|song and everything))$|^(start over|start fresh|new project|start a new project)$"))
    {
        r.say.add ("To start over, open the Project menu and choose New. To empty only this pattern, say \"clear the pattern\"; to empty the playlist, say \"clear the playlist\".");
        return true;
    }
    if (const auto p = numbered (t); js::truthy (p) && has (t, L"^(go to|select|switch to|open|show|edit|pattern)\\b"))
    {
        r.act ({ { "do", "selectPattern" }, { "pattern", js::get (p, "id") } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("You're on " + js::get (p, "name").toString() + " now.");
        return true;
    }
    if (const auto m = match (raw, L"^(?:go to|select|switch to|open|show|edit)\\s+(?:the\\s+)?(?:pattern\\s+(.+)|(.+?)\\s+pattern)$"); ! m.isEmpty())
        if (const auto p = model::findPat (S, (m[1] + m[2]).trim().unquoted()); js::truthy (p))
        {
            r.act ({ { "do", "selectPattern" }, { "pattern", js::get (p, "id") } });
            r.act ({ { "do", "open" }, { "window", "rack" } });
            r.say.add ("You're on " + js::get (p, "name").toString() + " now.");
            return true;
        }
    // --- into the song
    if (has (t, L"\\b(add|put|place|drop|stick|use)\\b.*\\b(pattern|it|this|that)\\b.*\\b(song|playlist|arrangement|timeline)\\b"))
    {
        const auto p = model::curPat (S);
        const auto id = js::get (p, "id").toString();
        const double len = std::max (16.0, js::toNumber (js::get (p, "len")));
        // on the track it already has, after its last clip; else on the first free track
        int track = -1;
        double end = 0;
        std::set<int> used;
        if (const auto* clips = js::get (S, "clips").getArray())
            for (auto& k : *clips)
            {
                const int tr = static_cast<int> (js::toNumber (js::get (k, "t")));
                used.insert (tr);
                if (js::get (k, "p").toString() == id && (track < 0 || tr == track))
                {
                    track = tr;
                    end = std::max (end, js::toNumber (js::get (k, "s")) + model::clipLen (S, k));
                }
            }
        for (int i = 0; track < 0; ++i)
            if (used.count (i) == 0)
                track = i;
        const auto n = match (t, L"(\\d+) ?(times|x)\\b"), at = match (t, L"\\b(?:at|from|on) bar (\\d+)");
        const auto bars = match (t, L"\\bfor (\\d+) bars?\\b");
        const int times = ! n.isEmpty() ? std::clamp (n[1].getIntValue(), 1, 32) : ! bars.isEmpty() ? std::clamp (juce::roundToInt (bars[1].getIntValue() * 16 / len), 1, 32) : has (t, L"\\btwice\\b") ? 2 : 1;
        const int bar = ! at.isEmpty() ? std::max (1, at[1].getIntValue()) : static_cast<int> (std::ceil (end / 16)) + 1;
        r.act ({ { "do", "place" }, { "pattern", id }, { "track", track + 1 }, { "bar", bar }, { "repeat", times } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        r.say.add (js::get (p, "name").toString() + " is in the playlist from bar " + String (bar) + (times > 1 ? ", " + String (times) + " times in a row" : String()) + ". Press Space to hear the song.");
        return true;
    }
    // --- sidechain
    if (has (t, L"\\b(side.?chain(ed|ing)?|duck(s|ing)?|pump(s|ing)?)\\b"))
    {
        const auto parts = match (t, L"^(.*?)\\b(?:to|under|when|with|from|by|against)\\b(.*)$");
        auto what = targetsIn (parts.isEmpty() ? t : parts[1], S), src = targetsIn (parts.isEmpty() ? String() : parts[2], S);
        const bool off = has (t, offRe);
        if (what.list.empty() || what.all || what.drums)
        {
            r.act ({ { "do", "autoSidechain" }, { "on", ! off } });
            r.say.add (off ? "The auto sidechain is off." : "Everything melodic dips when the kick hits now. The Sidechain button next to the metronome opens its curve.");
            return true;
        }
        if (src.list.empty())
            src = targetsIn ("kick", S);
        if (src.list.empty() && ! off)
        {
            r.say.add ("There's no kick to duck under yet. Say \"add a kick\" first.");
            return true;
        }
        for (auto& c : what.list)
            if (off)
                r.act ({ { "do", "sidechain" }, { "channel", idOf (c) } });
            else if (idOf (c) != idOf (src.list.front()))
                r.act ({ { "do", "sidechain" }, { "channel", idOf (c) }, { "source", idOf (src.list.front()) }, { "amount", std::min (1.0, .6 + .2 * (amountOf (t) - 1)) } });
        cx.about (what);
        r.say.add (off ? "No more ducking on " + what.names() + "." : what.names().substring (0, 1).toUpperCase() + what.names().substring (1) + (what.list.size() > 1 ? " dip" : " dips") + " each time the " + nameOf (src.list.front()) + " plays.");
        return true;
    }
    // --- delete and clear
    if (has (t, L"^(clear|empty|wipe|reset|erase)\\b"))
    {
        if (has (t, L"\\b(playlist|arrangement|song|timeline)\\b"))
        {
            r.act ({ { "do", "clearSong" } });
            r.say.add ("The playlist is empty. Your patterns are still there.");
            return true;
        }
        auto tg = cx.resolve (t, false);
        if (has (t, L"\\b(pattern|everything|steps|notes)\\b") && (! tg.any() || tg.master || tg.all))
            tg = targetsIn ("everything", S);
        if (tg.list.empty())
            return false;
        for (auto& c : tg.list)
            if (js::get (c, "type").toString() != "vocal")
                r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
        cx.about (tg);
        r.say.add ("Cleared " + tg.names() + " in this pattern.");
        return true;
    }
    if (has (t, L"^(delete|remove|get rid of|take (out|away)|lose|throw (out|away))\\b") && ! has (t, L"\\b(octaves?|semi.?tones?|volume|reverb|delay|echo|drive|distortion|swing|highs|lows|mids|low ?end|from the)\\b"))
    {
        auto tg = cx.resolve (t, false);
        if (tg.all || tg.master || tg.drums || tg.list.empty())
        {
            if (tg.missing.isNotEmpty())
            {
                r.say.add ("There's no " + soundNameOf (tg.missing).toLowerCase() + " in this project.");
                return true;
            }
            return false;
        }
        for (auto& c : tg.list)
            r.act ({ { "do", "deleteChannel" }, { "channel", idOf (c) } });
        r.say.add ("Removed " + tg.names() + ". Undo under this message brings " + (tg.list.size() > 1 ? "them" : "it") + " back.");
        cx.last.clear();
        return true;
    }
    // --- another sound on a channel
    {
        auto m = match (t, L"^(?:change|swap|switch|replace|turn|exchange)\\s+(?:out\\s+)?(.+?)\\s+(?:to|with|for|into)\\s+(.+)$");
        if (m.isEmpty())
            m = match (t, L"^make\\s+(.+?)\\s+(?:sound like|into|play|be|an?)\\s+(.+)$");
        String what = m[1], to = m[2];
        if (m.isEmpty())
            if (const auto u = match (t, L"^(?:use|try|put)\\s+(.+?)\\s+(?:for|on|instead of|as)\\s+(?:the |my )?(.+)$"); ! u.isEmpty())
            {
                what = u[2];
                to = u[1];
            }
        if (to.isNotEmpty() && ! has (what, L"^(me|an?|some)\\b") && ! has (to, L"\\b(beat|louder|quieter|faster|slower|bit|chords?|melody|bpm)\\b"))
        {
            auto tg = targetsIn (what, S);
            if (tg.list.empty() && has (what, itRe))
                tg = cx.resolve (what, true);
            if (tg.list.size() == 1 && js::get (tg.list.front(), "type").toString() != "vocal")
            {
                const auto snd = soundFor (to);
                if (snd.isEmpty())
                    return noSound (to);
                r.act ({ { "do", "sound" }, { "channel", idOf (tg.list.front()) }, { "sound", snd } });
                cx.about (tg);
                r.say.add ("The " + nameOf (tg.list.front()) + " plays " + soundNameOf (snd) + " now. Its notes are the same.");
                return true;
            }
        }
    }
    // --- a new channel
    if (const auto m = match (t, L"^(?:add|insert|include|bring in|put in|throw in|load|get me|give me|i need|i want|need|want|get)\\s+(?:in\\s+)?(?:me\\s+)?(?:(an?|some|another|the|more|new)\\s+)?(.+)$"); ! m.isEmpty())
    {
        auto what = replaced (m[2], L"\\b(to|on|in) (the |this |my )?(song|beat|project|rack|channel rack|mix|track|pattern)\\b", L" ").trim();
        what = replaced (what, L"\\b(kick|bass|snare|steel|log|tom) ?drums?\\b", L"$1").trim(); // (one drum, not drums)
        if (has (what, L"^(new )?(sampler|sample channel)( channel)?$"))
        {
            r.act ({ { "do", "sampler" } });
            r.say.add ("A sampler channel is in the rack. Load a sound into it, or drop an audio file on it.");
            return true;
        }
        if (has (what, L"\\b(effects?|fx) (to|on|for)\\b|^(effects?)$"))
        {
            r.say.add ("Which one? I can turn up reverb, delay, drive or stereo width: say \"more reverb on the lead\". All of a channel's effects are on its strip in the mixer (F9).");
            return true;
        }
        // (a change to what is there: "make the pad wider", "add some delay to the clap")
        if ((m[1] == "the" && has (t, L"^(make|get|need|want|i need|i want)\\b"))
            || has (what, L"\\b(delay|reverb|echo|distortion|drive|saturation|width|stereo|swing|eq|lows|mids|highs|treble|low ?end|top ?end|bass (to|on|in)|sparkle|warmth|volume|glide|punch|attack|release|louder|quieter|wider|"
                          L"narrower|brighter|darker|softer|shorter|longer|tighter|warmer|slower|faster|higher|deeper|sidechain)\\b"))
            return false;
        // (what is written rather than added: the makers' work)
        if (has (what, L"\\b(beats?|grooves?|rhythm|drums?|patterns?|chords?|progression|harmony|melod(y|ies)|bass ?lines?|riffs?|hooks?|arp(eggio)?s?|tune|song|loop|idea|variation|fill|vocals?|energy|bounce|effects?|automation|channel|instrument|sounds?|everything|something)$"))
            return false;
        if (has (what, L"^(bass|melody|lead)$") && m[1] != "another" && m[1] != "new")
            return false;
        if (what.length() < 2 || juce::StringArray::fromTokens (what, " ", "").size() > 5)
            return false;
        const auto snd = soundFor (what);
        if (snd.isEmpty())
            return t.startsWith ("add") || t.startsWith ("load") ? noSound (what) : false;
        r.act ({ { "do", "addChannel" }, { "sound", snd } });
        const auto* s = model::SoundCatalog::builtIn().find (snd);
        r.say.add ("Added " + soundNameOf (snd) + " to the channel rack. " + (s != nullptr && s->kind == "drum" ? "Click its squares, or tell me when it should hit (\"on beats 2 and 4\")."
                                                                                                                : "Open the piano roll (F7) to give it notes, or say \"write a melody on " + soundNameOf (snd).toLowerCase() + "\"."));
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// answers: about the project, about the sounds, about words, and about what to do
String capital (const String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

const std::vector<std::pair<const wchar_t*, const char*>>& glossary()
{
    static const std::vector<std::pair<const wchar_t*, const char*>> g {
        { L"bpm|tempo|beats per minute", "BPM is beats per minute: how fast the song is. Hip hop sits around 80 to 95, house around 120 to 128, trap around 130 to 150 (felt at half that) and drum and bass around 170 to 176. Say \"set the tempo to 140\" to change it." },
        { L"(a )?(key|musical key)", "The key is the home note and scale a song is built from, such as A minor. Notes from the key sound right together. Say \"set the key to F minor\" and the piano roll lights up the notes that fit." },
        { L"(a )?scale", "A scale is the set of notes a key uses. Major sounds happy, minor sounds sad or serious, dorian is minor with a hopeful touch, phrygian is dark, and pentatonic (five notes) is hard to get wrong." },
        { L"(a )?chords?", "A chord is several notes at once, usually three: a root, a third and a fifth. A minor is A, C and E. Say \"chords in A minor\" and I'll write a progression." },
        { L"(a )?(chord )?progression", "A progression is a row of chords that repeats, often four. The same four chords carry whole songs. Say \"chords in D minor\", or name them: \"chords Am F C G\"." },
        { L"(a )?(melody|lead|top ?line|hook|riff)", "The melody is the line you'd hum. Keep it to a few notes from the key, repeat it, and change its ending. Say \"write a melody\" for an idea." },
        { L"(an )?arpeggio|arp", "An arpeggio plays a chord's notes one after another instead of together. Say \"make an arp in A minor\"." },
        { L"(an? )?808s?", "An 808 is a deep, long bass drum from the Roland TR-808, played as a bass line in trap and hip hop. Turn up Glide on its channel to make its notes slide." },
        { L"reverb", "Reverb is the sound of a room around something. A little puts it in a space, a lot pushes it far away. Keep it off the kick and bass. Try \"more reverb on the lead\"." },
        { L"delay|echo", "Delay repeats a sound like an echo, in time with the song. It fills gaps after vocals and melodies. Try \"add delay to the lead\"." },
        { L"(an? )?eq|equali[sz](er|ation)|equali[sz]er", "EQ turns ranges of a sound up or down: lows (boom), mids (body), highs (sparkle). Cutting lows from everything except the kick and bass clears up most mixes. Each strip in the mixer (F9) has one." },
        { L"(a )?compress(ion|or)", "Compression turns down the loudest moments so the rest can come up, which makes a sound steadier and closer. Vocals nearly always have some; it's in the vocal studio's chain." },
        { L"side.?chain(ing)?|ducking", "Sidechain dips one sound when another plays, usually the bass when the kick hits, so both are heard. It's also the pumping of house music. Try \"sidechain the bass to the kick\"." },
        { L"(a )?(clipper|limiter)|clipping", "Clipping is what happens when a signal is louder than it can be: the tops are cut off and it distorts. The clipper on the Master strip does it gently on purpose, which makes a song louder." },
        { L"saturation|distortion|drive|overdrive", "Drive bends the wave and adds overtones: a little warms a sound and helps a bass be heard on small speakers, a lot distorts it. Try \"add some drive to the bass\"." },
        { L"swing|shuffle", "Swing delays every second step a little, so a beat bounces instead of marching. Try \"more swing\"." },
        { L"velocity", "Velocity is how hard a note is hit. Varying it makes a beat sound played. Scroll over a lit step, or drag the stems under the notes in the piano roll." },
        { L"quanti[sz](e|ing|ation)", "Quantizing moves notes onto the grid so they're exactly in time. It's under Tools in the piano roll." },
        { L"(a )?pattern", "A pattern is a short loop: a drum beat, a bass line or both. You build a song by placing patterns in the playlist (F5)." },
        { L"(the )?playlist|(the )?arrangement|arranging", "The playlist (F5) is where the song is put together: patterns are placed on a timeline, left to right." },
        { L"(a )?channel|(the )?channel rack", "A channel is one sound: a kick, a piano, a sample. The channel rack (F6) lists them, with a row of steps for each." },
        { L"(the )?mixer|mixing|a mix", "Mixing is balancing the sounds: levels first, then panning, EQ and effects. The mixer (F9) has a strip for every channel." },
        { L"mastering|(a )?master", "Mastering is the last step: making the finished mix as loud and balanced as other songs. The Master strip in the mixer has the clipper, width and final volume." },
        { L"(a )?sampler|sampling|(a )?sample", "A sample is a recorded sound. The sampler plays one as an instrument: trim it, tune it, chop it into slices. \"Save to new channel\" keeps the result as a sound of its own." },
        { L"(a )?loop", "A loop is a piece that repeats. Patterns loop by themselves; drag across the ruler in the playlist to loop part of the song." },
        { L"automation", "Automation changes a knob over time, such as a filter that opens before the drop. Right-click a knob and choose \"Automate in the playlist\"." },
        { L"panning|pan", "Panning places a sound left or right. Keep the kick, bass and vocal in the middle and spread the rest. Try \"pan the hats right a bit\"." },
        { L"(an? )?(octave|semi.?tone)", "A semitone is one key on the piano to the next. Twelve of them make an octave: the same note, higher. Try \"tune the lead up an octave\"." },
        { L"(a )?(time signature|bar|measure)s?", "A bar is four beats here, or 16 steps in the channel rack. Most sections of a song last 4, 8 or 16 bars." },
        { L"(a )?(filter|low.?pass|high.?pass|cut.?off)", "A filter removes part of a sound: a low-pass takes away the highs and makes it darker, a high-pass takes away the lows. The Tone knob on a channel is one, and the sampler has a fuller one." },
        { L"(an )?envelope|adsr|attack|release|sustain", "An envelope is how a note grows and dies: attack (how fast it starts), decay and sustain (what it does while held), release (how long it fades after you let go)." },
        { L"(a )?glide|portamento|slides?", "Glide lets notes slide into each other instead of stepping. It works on notes that touch or overlap. Try \"glide on the 808\"." },
        { L"latency|buffer size|asio", "Latency is the time between playing a key and hearing it. It's set by the audio engine's buffer: smaller is quicker, larger is safer against crackling. It's in Settings under Audio." },
        { L"(a )?(vst|plug.?ins?)", "A VST3 plug-in is an instrument or effect made by someone else that runs inside Beatbench." },
        { L"midi", "MIDI is notes without sound: which key, when and how hard. A MIDI keyboard plays Beatbench's sounds, and a MIDI file brings in a song's notes." },
        { L"(a )?(stem|bounce|render)s?", "Rendering (or bouncing) turns the project into an audio file. Export in the toolbar does that." },
        { L"(a )?drop", "The drop is where the full beat comes in after a build-up. Taking the drums out for a bar just before makes it hit harder." },
        { L"(a )?(bridge|verse|chorus|intro|outro)s?", "Songs are built in sections: an intro, verses that tell the story, a chorus that repeats, a bridge that breaks it up, and an outro. Eight bars each is a good start." },
    };
    return g;
}

const std::vector<std::pair<const wchar_t*, const char*>>& advice()
{
    static const std::vector<std::pair<const wchar_t*, const char*>> a {
        { L"\\b(mudd?y|mud|boomy|unclear|messy)\\b", "Mud is too many sounds in the lows. In the mixer (F9), turn the EQ's low band down on everything except the kick and bass, and take the reverb off both. You can also tell me: \"cut the lows on the pad\"." },
        { L"\\b(too quiet|loud enough)\\b", "I can't hear it, but your ears can: turn the volume low and check that the kick, the snare and the lead are still there. If one isn't, tell me: \"turn up the drums\"." },
        { L"\\b(chords?|progressions?)\\b", "Four that always work: **Am F C G** (wistful), **C G Am F** (bright), **Dm G C Am** (jazzy) and **Fm C# G# D#** (dark). Say \"chords Am F C G\" to hear one, or \"sad chords in E minor\" and I'll pick." },
        { L"\\b(too loud|clipp?ing|in the red|peaking)\\b", "The meter on the Master strip in the mixer (F9) tells: if it goes into the red, turn the loudest channels down rather than the master. Or tell me which one it is: \"the kick is too loud\"." },
        { L"\\bkey\\b", "Pick one that suits the singer or your samples; if there are none, A minor and F minor are common for dark songs, C major and G major for bright ones. Say \"set the key to F minor\" and the piano roll shows its notes." },
        { L"\\b(loud(er)?|loudness|as loud)\\b", "For a louder song: get the kick and bass sitting right first, turn down anything that isn't needed, then select Master in the mixer and use the soft clipper with a little drive. Turning everything up only makes it distort." },
        { L"\\b(punch(y|ier)?|hit(s)? hard(er)?|knock|slap)\\b", "To make drums hit: pick a stronger sample first, layer a clap on the snare, sidechain the bass to the kick, and leave space around the hits. A little drive on the drums helps. Try \"sidechain the bass to the kick\"." },
        { L"\\b(professional|pro|better|good|nice|cleaner|quality)\\b", "What helps most, in order: good sounds, few of them, a clear balance (kick, bass and lead loudest), lows only in the kick and bass, some width on pads, and a change every 4 or 8 bars. Listen next to a song you like at the same volume." },
        { L"\\b(empty|bare|full(er)?|thin|missing|boring|repetitive|same|bland|dry)\\b", "To fill a thin beat: add a pad playing the chords quietly, a counter melody an octave up, a shaker on the offbeats, and some reverb on the melody. If it feels repetitive, take something out for a bar every eight." },
        { L"\\b(crackl|click(s|ing)|pops?|popping|bit.?crush|distort(ed|s|ing)?|glitch|stutter|crunchy)", "Crackling usually means the computer can't keep up: open Settings, Audio, and choose the Stable engine, and close games and browsers. If only one sound distorts, its channel or the Master is too loud." },
        { L"\\b(stuck|ideas?|inspir|writer'?s block|start(ed)?|begin)\\b", "Start with whatever comes easiest and loop it: say \"make me something\" for a full loop, change the sounds until it feels like yours, then mute parts to find what matters. Limits help: four sounds, one key." },
        { L"\\bpattern (longer|shorter)|length of (a|the|my) pattern|pattern length\\b", "The length box at the top of the channel rack (F6) sets it: one, two or four bars. Or say \"make this pattern longer\"." },
        { L"\\b(finish|arrange|structure|full song|whole song|longer)\\b", "To turn a loop into a song: copy it across 32 bars in the playlist (F5), then take things away. Intro without drums, verse without the melody, everything in the chorus. Say \"make a song\" to see an example." },
        { L"\\b(vocals?|voice|sing(ing)?|rap(ping)?) (sound|sit|better|clear)", "For clear vocals: record close to the mic with the count-in on so noise cancel learns the room, turn on auto-tune lightly, then a little compression and reverb. Turn the melody down while someone sings." },
        { L"\\b(mix|balance)\\b", "Mix in this order: pull every fader down, bring up the kick, then the bass, then the vocal or melody, then the rest until you just notice each one. Then pan, then EQ out lows you don't need, then reverb." },
    };
    return a;
}

String list (const juce::StringArray& a, int limit = 8)
{
    auto b = a;
    b.removeRange (limit, std::max (0, b.size() - limit));
    return b.joinIntoString (", ") + (a.size() > limit ? " and " + String (a.size() - limit) + " more" : String());
}

std::optional<LocalReply> answer (const String& t, const juce::var& S)
{
    const auto say = [] (const String& s) { return std::optional<LocalReply> (LocalReply { s, {} }); };
    const auto* chans = js::get (S, "channels").getArray();
    const auto* pats = js::get (S, "patterns").getArray();

    // --- small talk
    if (has (t, L"^(hi|hey|hello|yo|sup|hiya|howdy|good (morning|afternoon|evening)|what'?s up|wassup)( there| beatbench| man| dude| bro)?[!. ]*$"))
        return say ("Hi! Tell me what you'd like: \"make a trap beat\", \"add a real piano\", \"more reverb on the lead\". Or ask how something works.");
    if (has (t, L"^(thanks?|thank you|thx|ty|cheers|nice( one)?|cool|great|awesome|perfect|good job|well done|love it|sick|dope|amazing|lit|fire)( (so|very) much| a lot| man| bro| you)?[!. ]*$"))
        return say ("You're welcome. What's next: a bass line, a melody, or a second pattern?");
    if (has (t, L"^(bye|goodbye|see (you|ya)|later|good ?night)\\b"))
        return say ("See you. Your work is saved automatically; Ctrl+S keeps it as a file of its own.");
    if (has (t, L"\\b(who|what) are you\\b|\\bare you (an? )?(ai|bot|robot|real|human)\\b"))
        return say ("I'm Beatbench's built-in helper. I work on this computer without the internet: I know a lot of phrases, but I'm not an AI model. For free conversation, connect one in Settings, Assistant.");
    if (has (t, L"\\b(what (can|do) (you|u|i) (do|say|ask|know|help|understand)|what (commands|things)|list (of )?commands|commands|what are (your|the) (commands|options)|how do(es)? (you|this|the (assistant|helper)) work|how do i use you)\\b|^(help|help me|menu|\\?)[!. ]*$"))
        return say ("Here is what I understand. Several at once works too (\"add a flute and make it quieter\").\n\n"
                    "**Learn:** teach me to make a house beat (a tutorial: you do it, I show where)\n"
                    "**Write:** make a drill beat, chords in D minor, chords Am F C G, a sad piano melody, a bass line, an arp, make me something, make a song\n"
                    "**Drums:** kick on every beat, snare on 2 and 4, hats on the offbeats, hat roll\n"
                    "**Sounds:** add a real violin, swap the clap for a snare, remove the pad, rename the lead to Hook, what flutes do you have?\n"
                    "**Mix:** polish it, make it fuller, layer the lead with strings, the bass is too loud, mute the hats, more reverb on the lead, pan the hats right, make the pad darker, tune the lead up an octave, sidechain the bass to the kick\n"
                    "**Song:** tempo 140, faster, key of F minor, more swing, put this pattern in the song 4 times, loop bars 5 to 8, fade out, play, stop, undo\n"
                    "**Ask:** where is the mixer, what is sidechain, why is my mix muddy, what's the tempo, what should I add next?");

    // --- the project
    const bool q = has (t, L"^(what|which|how|is|are|do|does|tell me|show me|list|am)\\b");
    if (q && has (t, L"\\b(what('?s| is| are)|which|tell me|how fast|current)\\b.*\\b(tempo|bpm|fast|speed)\\b") && ! has (t, L"\\b(what (is|are|does|'s) (a |the )?(tempo|bpm)( mean)?$)|how (do|can) i\\b"))
        return say ("The tempo is " + String (js::toNumber (js::get (S, "bpm"))) + " BPM. Say \"set the tempo to 128\", \"faster\" or \"slow it down a bit\".");
    if (q && has (t, L"\\b(what|which|tell me)\\b.*\\b(key|scale)\\b.*\\b(in|this|song|current|my|using|on|are we)\\b"))
    {
        const auto sc = js::get (S, "scale").toString();
        return say (sc == "off" || sc.isEmpty() ? String ("No key is set, so I use A minor when I write. Say \"set the key to C major\" to pick one.")
                                                : "The song's key is " + model::noteNames()[static_cast<size_t> (static_cast<int> (js::toNumber (js::get (S, "key"))) % 12)] + " " + sc + ".");
    }
    if (q && has (t, L"\\b(how many|what|which|list)\\b.*\\b(channels?|instruments?|tracks?)\\b.*\\b(have|there|are|in|using|got|my)\\b") && chans != nullptr && ! has (t, L"\\b(how do|what is|what are) (a |an )?channels?$"))
    {
        juce::StringArray n;
        for (auto& c : *chans)
            n.add (nameOf (c));
        return say ("There " + String (n.size() == 1 ? "is 1 channel" : "are " + String (n.size()) + " channels") + ": " + list (n, 20) + ".");
    }
    if (q && has (t, L"\\b(how many|which|what|list)\\b.*\\bpatterns\\b") && pats != nullptr && ! has (t, L"\\bhow do i\\b"))
    {
        juce::StringArray n;
        for (auto& p : *pats)
            n.add (js::get (p, "name").toString());
        return say ("There " + String (n.size() == 1 ? "is 1 pattern" : "are " + String (n.size()) + " patterns") + ": " + list (n, 20) + ". You're on " + js::get (model::curPat (S), "name").toString() + ".");
    }
    if (has (t, L"\\bhow long is\\b.*\\b(song|track|it|this)\\b|\\b(song|track) length\\b"))
    {
        const double steps = model::songLen (S), sec = steps * model::stepSec (S);
        return say ("The song is " + String (juce::roundToInt (steps / 16)) + " bars, which is " + String (static_cast<int> (sec) / 60) + ":" + String (static_cast<int> (sec) % 60).paddedLeft ('0', 2) + " at this tempo.");
    }
    // --- the sounds there are
    if (const auto m = match (t, L"^(?:what|which|do you have|have you got|are there|is there|got|list|show me)(?: kinds? of| sorts? of)?(?: any| all| the| an?| some)?\\s+(.+?)(?:\\s+(?:sounds?|samples?|instruments?))?(?:\\s+(?:do you have|are there|have you got|can i use|do we have|in (?:the )?(?:library|browser)|is there))?[?. ]*$");
        ! m.isEmpty() && (has (t, L"\\b(do you have|are there|have you got|can i use|is there|got|list|do we have)\\b") || has (t, L"\\bsounds?\\b")))
    {
        const auto what = replaced (m[1], L"\\b(sounds?|samples?|instruments?|real|good|nice)\\b", L" ").trim();
        juce::StringArray n;
        if (what.length() > 2 && ! has (what, L"\\b(way|button|knob|setting|shortcut|option|mode)\\b"))
            for (auto* s : model::SoundCatalog::builtIn().search (what, 30, has (t, L"\\b(real|live|acoustic|organic)\\b") ? model::SoundNature::organic : model::SoundNature::all))
                n.addIfNotAlreadyThere (s->name);
        if (! n.isEmpty())
            return say ("For \"" + what + "\" there is " + list (n, 10) + ". Say \"add " + n[0].toLowerCase() + "\", or search the browser on the left to hear them.");
    }
    // --- what next
    if (has (t, L"\\bwhat (should|could|can|do) i (add|do|make|try|put)( next| now| here| in)?|what'?s (next|missing)|what (does|is) (it|this|my (beat|song)) (need|missing)|any (ideas|suggestions)|suggest\\b"))
    {
        const auto hasKind = [&] (std::initializer_list<const char*> cats)
        {
            if (const auto* cs = js::get (S, "channels").getArray())
                for (auto& c : *cs)
                    for (auto* k : cats)
                        if (catOf (c) == k)
                        {
                            const auto cell = js::get (js::get (model::curPat (S), "data"), idOf (c));
                            if (js::get (cell, "notes").size() > 0)
                                return true;
                            if (const auto* st = js::get (cell, "steps").getArray())
                                for (auto& v : *st)
                                    if (js::toNumber (v) > 0)
                                        return true;
                        }
            return false;
        };
        if (! hasKind ({ "Kicks", "Snares", "Claps", "Hats" }))
            return say ("This pattern has no drums yet. Say \"make a house beat\", or \"kick on every beat\" to build one yourself.");
        if (! hasKind ({ "Bass", "808s" }))
            return say ("The drums are there; a bass line is the natural next step. Say \"write a bass line\".");
        if (! hasKind ({ "Pads", "Keys", "Chords & Stabs" }))
            return say ("You have drums and bass. Chords would give it a mood: say \"sad chords on piano\" or \"dreamy chords\".");
        if (! hasKind ({ "Leads", "Plucks", "Mallets & Bells", "Strings & Brass" }))
            return say ("Drums, bass and chords are there. Now something to hum: say \"write a melody on flute\".");
        return say ("The loop is complete, so make it a song: say \"put this pattern in the song 4 times\", make a second pattern without the drums, and switch between them. Small changes every eight bars keep it alive.");
    }
    if (has (t, L"\\bdifference between\\b.*\\bpattern\\b|\\bpatterns? (vs|or) (a )?songs?\\b"))
        return say ("A pattern is a short loop, like a drum beat. The song is the playlist (F5), where patterns are placed one after another. In Pattern mode Play repeats the pattern you're on; in Song mode it plays the playlist.");
    // --- keys: the notes and chords that fit
    if (const auto m = match (t, (std::wstring (L"\\b(notes?|chords?)\\b.*\\b([a-g])\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"\\b").c_str()); ! m.isEmpty() && has (t, L"^(what|which|tell me|show me|list)\\b"))
        if (const auto k = keyOf (m[2], m[3]))
        {
            const auto scale = scaleNamed (m[4]);
            const auto* st = model::scaleSteps (scale);
            const auto key = model::noteNames()[static_cast<size_t> (*k)] + " " + scale;
            if (st != nullptr && m[1].startsWithIgnoreCase ("note"))
            {
                juce::StringArray n;
                for (int s : *st)
                    n.add (model::noteNames()[static_cast<size_t> ((*k + s) % 12)]);
                return say ("The notes of " + key + ": **" + n.joinIntoString (", ") + "**. Say \"set the key to " + key + "\" and the piano roll lights them up.");
            }
            if (st != nullptr && st->size() == 7)
            {
                juce::StringArray n;
                for (size_t d = 0; d < 7; ++d)
                {
                    const auto at = [&] (size_t i) { return (*st)[i % 7] + 12 * static_cast<int> (i / 7); };
                    const int third = at (d + 2) - at (d), fifth = at (d + 4) - at (d);
                    n.add (model::noteNames()[static_cast<size_t> ((*k + at (d)) % 12)] + (fifth == 6 ? "dim" : fifth == 8 ? "aug" : third == 3 ? "m" : ""));
                }
                return say ("These chords fit " + key + ": **" + n.joinIntoString (", ") + "**. Say \"chords " + n[0] + " " + n[5] + " " + n[2] + " " + n[6] + "\" to hear four of them.");
            }
        }
    // --- small talk that is no command
    if (has (t, L"^(ok(ay)?|yes|yep|yeah|sure|alright|k|got it|no|nope|nah|lol|haha+|hm+|idk|i don'?t know|nothing|never ?mind)[!. ]*$"))
        return say ("Alright. Say \"help\" for everything I can do, or \"make me something\" for a loop to start from.");
    if (has (t, L"\\b(bored|you suck|you'?re (bad|stupid|dumb|useless)|(this|that) (sucks|is (bad|trash|ass|terrible))|joke)\\b"))
        return say ("Fair enough. Try \"undo\" if I got something wrong, or \"surprise me\" and I'll write a new loop.");
    if (has (t, L"\\bwho (made|created|built|wrote) (you|this|beatbench)\\b"))
        return say ("Beatbench is a free, open source project. The About window in Settings has the details, and the Discord is where its community is.");
    if (has (t, L"\\blyrics?\\b"))
        return say ("Writing lyrics needs an AI provider: connect one in Settings, Assistant. I can give you something to sing over, though: say \"sad piano chords\".");
    // --- a word
    if (const auto m = match (t, L"^(?:what(?:'s| is| are| does| do)|whats|explain|define|describe|tell me about|meaning of|what do you mean by)\\s+(?:exactly\\s+)?(?:the (?:meaning|point|difference) of\\s+)?(.+?)(?:\\s+(?:mean|do|does|for|used for|in music))*[?. ]*$"); ! m.isEmpty())
        for (auto& [re, text] : glossary())
            if (has (m[1].trim(), (std::wstring (L"^(?:the )?(?:") + re + L")$").c_str()))
                return say (String (juce::CharPointer_UTF8 (text)));
    // --- advice
    if (has (t, L"^(why|is (my|the)|are (my|the)|what key|which key|what'?s a good|what is a good|what are (some )?good|good|how (do|can|to|should|would)|what makes|tips|any tips|advice|help)\\b|\\b(i'?m stuck|sounds? (bad|muddy|thin|empty|boring|weak|distorted|crunchy)|is (boring|repetitive|bland|empty)|writer'?s block|no ideas?)\\b") && (isQuestion (t) || t.startsWith ("tips") || t.startsWith ("any ") || t.startsWith ("advice") || t.startsWith ("help") || has (t, L"\\bis (boring|repetitive|bland|empty)\\b") || targetsIn (t, S).list.empty()))
        for (auto& [re, text] : advice())
            if (has (t, re) && ! has (t, L"\\b(record|import|export|save|open|metronome|undo|my (own )?samples?)\\b"))
                return say (String (juce::CharPointer_UTF8 (text)));
    return std::nullopt;
}

// numbers as words, so "eight bars" is "8 bars"
String digits (String t)
{
    static const std::vector<std::pair<const wchar_t*, const wchar_t*>> n { { L"\\btwo\\b", L"2" }, { L"\\bthree\\b", L"3" }, { L"\\bfour\\b", L"4" }, { L"\\bfive\\b", L"5" }, { L"\\bsix\\b", L"6" },
                                                                            { L"\\bseven\\b", L"7" }, { L"\\beight\\b", L"8" }, { L"\\btwelve\\b", L"12" }, { L"\\bsixteen\\b", L"16" } };
    for (auto& [w, d] : n)
        t = replaced (t, w, d);
    return t;
}
} // namespace

// ---------------------------------------------------------------------------
String cleaned (const String& question)
{
    auto t = question.replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x99")), "'").replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x9c")), "\"").replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x9d")), "\"");
    t = digits (replaced (t, L"\\s+", L" ").trim());
    // politeness and run-ups say nothing about what is wanted ("hi hat" isn't a greeting)
    for (int i = 0; i < 8; ++i)
    {
        const auto was = t;
        t = replaced (t, L"^(?:hey|hi(?=[ ,]+(?!hats?\\b))|hello(?= ?,)|yo|ok(?:ay)?|alright|so|um+|well|please|pls|plz|now|also|and|then|just|beatbench|(?:can|could|would|will) (?:you|u|we|ya)(?: please)?|"
                         L"i(?:'d| would) (?:like|love)(?: (?:you|it if you))?(?: to)?|i (?:want|need) (?:you )?to|i wanna|i'm trying to|help me(?: to)?(?= \\w)|let'?s|lets|go ahead and|try (?:to|and)|maybe|actually|quickly)\\b[ ,]*(?=\\S)", L"").trim();
        t = replaced (t, L"[ ,]*\\b(?:please|pls|plz|thanks|thank you|thx|for me|right now|if you can|if possible|bro|man|dude)[ .!?]*$", L"").trim();
        if (t == was || t.isEmpty())
            break;
    }
    return t.isEmpty() ? question.trim() : t.trimCharactersAtEnd (" .!?");
}

bool isQuestion (const String& text)
{
    return has (text.trim(), L"^(where|how|what|whats|which|why|when|who|show me|is|are|am|can i|do i|do you|does|did|explain|define|describe|tell me|teach me|have you|should i|list)\\b");
}

std::optional<LocalReply> answerFor (const String& text, const juce::var& project) { return answer (text.toLowerCase(), project); }

std::optional<LocalReply> commandFor (const String& text, const juce::var& project, const std::function<std::optional<LocalReply> (const String&)>& make)
{
    // the parts of a message: "add a flute and make it quieter, then mute the hats" ("2 and 4" stays together)
    juce::StringArray parts;
    {
        auto w = replaced (text, L"\\s*(?:;|[.!](?=\\s)|,?\\s*\\b(?:and then|then|and also|also|plus|but)\\b)\\s*", L"\n");
        w = replaced (w, L"\\s*(?:,|&|\\band\\b)(?!\\s*(?:and\\s+)?\\d)\\s*(?:and\\s+)?", L"\n");
        parts = juce::StringArray::fromLines (w);
        parts.trim();
        parts.removeEmptyStrings();
    }
    Context cx { project, {} };
    LocalReply out;
    juce::StringArray said, lost;
    String before, lastCommand;
    int understood = 0;
    const auto run = [&] (const String& raw, Reply& r)
    {
        const auto t = raw.toLowerCase();
        return stepsCommand (t, cx, r) || projectCommand (t, raw, cx, r) || (structureCommand (t, raw, cx, r)) || mixCommand (t, cx, r);
    };
    // only names, no verb: "the kick", "snare", "my bass"
    const auto bare = [&] (const String& p)
    {
        return targetsIn (p, project).any() && besidesNames (p, project).isEmpty();
    };
    for (auto part : parts)
    {
        part = cleaned (part);
        if (bare (part))
        {
            if (lastCommand.isEmpty())
            {
                before << (before.isEmpty() ? "" : " and ") << part; // "the kick and the snare are too loud"
                continue;
            }
            cx.instead = targetsIn (part, project); // "mute the kick and the snare": the same again
            Reply r;
            const bool ok = run (lastCommand, r);
            cx.instead.reset();
            if (ok)
            {
                out.actions.addArray (r.acts);
                said.addArray (r.say);
                ++understood;
                continue;
            }
        }
        const auto whole = before.isEmpty() ? part : before + " and " + part;
        before.clear();
        Reply r;
        const bool writing = has (whole, L"^(make|write|create|generate|give|compose|cook|build)\\b");
        const bool steps = ! writing && stepsCommand (whole.toLowerCase(), cx, r); // "put a snare on beat 3" isn't a beat to write
        if (const auto m = steps ? std::nullopt : make (whole)) // (it writes something)
        {
            out.actions.addArray (m->actions);
            said.add (m->say);
            lastCommand.clear();
            ++understood;
            continue;
        }
        if (steps || run (whole, r))
        {
            out.actions.addArray (r.acts);
            said.addArray (r.say);
            lastCommand = whole;
            ++understood;
            continue;
        }
        lost.add (whole);
    }
    if (understood == 0 || (! lost.isEmpty() && parts.size() > 1 && understood < lost.size()))
        return std::nullopt;
    // (one window at the end is enough)
    out.say = said.joinIntoString (" ");
    if (! lost.isEmpty())
        out.say << " I didn't get this part: \"" << lost.joinIntoString ("\", \"") << "\".";
    return out;
}

// ---------------------------------------------------------------------------
String respelled (const String& text, const juce::var& project)
{
    static const std::set<String> known = []
    {
        std::set<String> k;
        for (auto* words : { "add make write create give play stop pause start mute unmute solo unsolo louder quieter softer volume reverb delay echo distortion drive stereo width wider narrower pan left right "
                             "center middle tempo faster slower speed swing key scale major minor dorian phrygian mixolydian pentatonic harmonic pattern patterns playlist mixer piano roll channel rack sampler "
                             "vocal vocals studio sidechain browser export metronome undo redo clear delete remove rename swap replace change beat beats drums groove chords chord progression bass bassline melody "
                             "lead synth arpeggio hook riff song loop trap house techno drill phonk lofi reggaeton afrobeats jungle garage dubstep disco funk rock synthwave amapiano hyperpop ambient "
                             "happy dark dreamy emotional uplifting jazzy energetic aggressive kick snare clap hihat hats cymbal crash percussion shaker tambourine cowbell guitar violin cello trumpet trombone "
                             "saxophone flute clarinet organ strings brass marimba kalimba ukulele banjo harp choir octave semitone transpose brighter darker punchier offbeat offbeats every another "
                             "instrument sound sounds sample record recording settings automation velocity quantize equalizer compressor compression saturation arrangement bars tutorial" })
            for (auto& w : juce::StringArray::fromTokens (words, " ", ""))
                k.insert (w);
        return k;
    }();
    // words that are right as they are (never "corrected" into music)
    static const std::set<String> common = []
    {
        std::set<String> k;
        for (auto& w : juce::StringArray::fromTokens ("about after again also been being best both could does done down each even ever find from getting give good have hear help here into just keep kind know like little "
                                                      "long look made many more most much must need next nice only open other over please pretty really same should show some something still sure take than that them then "
                                                      "there these they thing things think this those through time turn under until very want well were what when where which while will with without work would your "
                                                      "place bring drop change party store phone money friend water world people great small large black white green where's could've computer", " ", ""))
            k.insert (w);
        return k;
    }();
    std::set<String> names;
    if (const auto* chans = js::get (project, "channels").getArray())
        for (auto& c : *chans)
            for (auto& w : juce::StringArray::fromTokens (plain (nameOf (c)), " ", ""))
                if (w.length() > 3)
                    names.insert (w);
    const auto distance = [] (const String& a, const String& b)
    {
        // edits to turn a into b; two letters swapped count as one
        const int n = a.length(), m = b.length();
        std::vector<std::vector<int>> d (static_cast<size_t> (n + 1), std::vector<int> (static_cast<size_t> (m + 1)));
        for (int i = 0; i <= n; ++i)
            for (int j = 0; j <= m; ++j)
            {
                auto& x = d[static_cast<size_t> (i)][static_cast<size_t> (j)];
                if (i == 0 || j == 0)
                {
                    x = i + j;
                    continue;
                }
                x = std::min ({ d[static_cast<size_t> (i - 1)][static_cast<size_t> (j)] + 1, d[static_cast<size_t> (i)][static_cast<size_t> (j - 1)] + 1,
                                d[static_cast<size_t> (i - 1)][static_cast<size_t> (j - 1)] + (a[i - 1] == b[j - 1] ? 0 : 1) });
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                    x = std::min (x, d[static_cast<size_t> (i - 2)][static_cast<size_t> (j - 2)] + 1);
            }
        return d[static_cast<size_t> (n)][static_cast<size_t> (m)];
    };
    auto words = juce::StringArray::fromTokens (text, " ", "");
    for (auto& w : words)
    {
        const auto bareWord = w.toLowerCase().trimCharactersAtEnd (",.!?;:");
        if (bareWord.length() < 4 || bareWord.containsAnyOf ("0123456789'") || known.count (bareWord) != 0 || common.count (bareWord) != 0 || names.count (bareWord) != 0)
            continue;
        const int allowed = bareWord.length() < 7 ? 1 : 2;
        String best;
        int bestD = allowed + 1;
        for (const std::set<String>* from : { &known, static_cast<const std::set<String>*> (&names) })
            for (auto& k : *from)
                if (k.length() > 3 && std::abs (k.length() - bareWord.length()) <= allowed)
                    if (const int d = distance (bareWord, k); d < bestD)
                    {
                        bestD = d;
                        best = k;
                    }
        if (best.isNotEmpty())
            w = best + w.substring (bareWord.length());
    }
    return words.joinIntoString (" ");
}
} // namespace bb::assistant
