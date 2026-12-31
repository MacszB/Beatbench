#include "assistant/HelperWords.h"
#include "model/PatternMix.h"

#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <set>

namespace bb::assistant::words
{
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

namespace
{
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
        { L"\\b(kicks?|kick ?drums?|bass ?drums?|kik|bd|thump)\\b", { "Kicks" }, "kick" },
        { L"\\b(snares?|snare ?drums?|snr|sd)\\b", { "Snares" }, "snare" },
        { L"\\b(hand)?claps?\\b", { "Claps" }, "clap" },
        { L"\\b(rims?|rim ?shots?|snaps?|finger ?snaps?)\\b", { "Rims & Snaps" }, "rim" },
        { L"\\b(hi.?hats?|high.?hats?|closed.?hats?|hats?|hh|hihats?)\\b", { "Hats" }, "hat" },
        { L"\\b(cymbals?|crash(es)?|rides?)\\b", { "Cymbals" }, "crash" },
        { L"\\btoms?\\b", { "Toms" }, "tom" },
        { L"\\b(perc|percs|percussions?|shakers?|tambourines?|tambs?|congas?|bongos?|cow ?bells?|maracas?|wood ?blocks?|claves?|triangles?|guiros?|cabasas?)\\b", { "Percussion" }, "shaker" },
        { L"\\b808s?\\b", { "808s", "Bass" }, "808" },
        { L"\\b(bass|basses|bass ?lines?|sub|subs|sub ?bass|low ?end)\\b", { "Bass", "808s" }, "bass" },
        { L"\\b(leads?|lead ?lines?|leed|synths?|melod(y|ies)|melo|main (line|sound)|counter ?melod(y|ies)|top ?lines?|hooks?|riffs?|arps?|arpeggios?)\\b|\\b(a|the|guitar|piano|synth) solo\\b", { "Leads", "Plucks", "Mallets & Bells", "Strings & Brass" }, "lead" },
        { L"\\b(plucks?|guitars?|harps?|banjos?|ukuleles?)\\b", { "Plucks" }, "pluck" },
        { L"\\b(keys|keyboards?|pianos?|organs?|rhodes|electric pianos?|e.?pianos?)\\b", { "Keys" }, "keys" },
        { L"\\b(pads?|atmospheres?|ambien(ce|t)s?)\\b", { "Pads" }, "pad" },
        { L"\\b(chords?|chord progressions?|harmon(y|ies)|progressions?)\\b", { "Pads", "Keys", "Chords & Stabs" }, "pad" },
        { L"\\b(bells?|mallets?|marimbas?|vibraphones?|xylophones?|kalimbas?)\\b", { "Mallets & Bells" }, "bell" },
        { L"\\b(strings|violins?|cellos?|violas?|orchestras?|brass|trumpets?|trombones?|horns?|sax(es|ophones?)?|flutes?|clarinets?)\\b", { "Strings & Brass" }, "strings" },
        { L"\\b(vox|choirs?|vocal chops?)\\b", { "Vox", "Vocal Chops" }, "vox" }, { L"\\b(vocals?|voices?|vocal words?|spoken words?)\\b", { "Vocal Words", "Vocal Chops", "Vox" }, "vocal" },
        { L"\\b(fx|sfx|risers?|sweeps?|impacts?|sound effects?)\\b", { "FX" }, "riser" },
    };
    return k;
}
} // namespace

const Cats& drumCats()
{
    static const juce::StringArray d { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Percussion", "Toms", "Cymbals" };
    return d;
}

String catOf (const juce::var& ch)
{
    const auto* s = model::SoundCatalog::builtIn().find (js::get (ch, "type").toString());
    return s != nullptr ? s->cat : String();
}
String plain (const String& s) { return replaced (s.toLowerCase(), L"[^a-z0-9#]+", L" ").trim(); }
String nameOf (const juce::var& ch) { return js::get (ch, "name").toString(); }
String idOf (const juce::var& ch) { return js::get (ch, "id").toString(); }

String Targets::names() const
{
    if (master)
        return "the whole song";
    if (all)
        return but.isNotEmpty() ? "everything but " + but : String ("every channel");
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
        const auto not_ = match (t, (std::wstring (exceptRe) + L"(.*)$").c_str());
        const auto left = not_.isEmpty() ? Targets() : targetsIn (not_[2], S);
        r.but = left.list.empty() ? String() : left.names();
        for (auto& c : *chans)
            if (std::none_of (left.list.begin(), left.list.end(), [&c] (auto& x) { return idOf (x) == idOf (c); }))
                r.list.push_back (c);
        return r;
    }
    // which play in the open pattern: of several kicks, "the kick" is the one that's heard
    const auto open = js::get (model::curPat (S), "data");
    const auto heard = [&open] (const juce::var& c)
    {
        const auto cell = js::get (open, idOf (c));
        const auto* st = js::get (cell, "steps").getArray();
        return js::get (cell, "notes").size() > 0 || (st != nullptr && std::any_of (st->begin(), st->end(), [] (auto& v) { return js::toNumber (v) > 0; }));
    };
    const auto kindOf = [] (const String& name) -> const Kind*
    {
        for (auto& k : kinds())
            if (const auto m = match (" " + name + " ", k.re); ! m.isEmpty() && m[0].trim() == name)
                return &k;
        return nullptr;
    };
    // the longest names first, so "Bass Drum" isn't also "Bass"
    std::vector<juce::var> byLength (chans->begin(), chans->end());
    std::stable_sort (byLength.begin(), byLength.end(), [] (auto& a, auto& b) { return nameOf (a).length() > nameOf (b).length(); });
    for (auto& c : byLength)
    {
        const auto n = plain (nameOf (c));
        if (n.length() < 2)
            continue;
        if (! heard (c)) // (a channel just called "Kick", when another kick plays here)
            if (const auto* k = kindOf (n))
                if (std::any_of (chans->begin(), chans->end(), [&] (auto& x) { return catOf (x) == catOf (c) && k->cats.contains (catOf (x)) && heard (x); }))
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
        const auto word = match (t, k.re)[0];
        t = replaced (t, k.re, L" ");
        // the first category it means that the project has
        bool found = false;
        for (auto& cat : k.cats)
        {
            // ("the violin", with a flute there as well: both are strings and brass, but only one is a violin)
            const auto alone = word.trim().trimCharactersAtEnd ("s");
            const auto called = [&] (const juce::var& c) { return alone.length() > 3 && (plain (nameOf (c)) + " " + plain (soundNameOf (js::get (c, "type").toString()))).contains (alone); };
            const bool mixed = cat == "Strings & Brass" || cat == "Percussion";
            const bool byName = mixed && std::any_of (chans->begin(), chans->end(), [&] (auto& c) { return catOf (c) == cat && called (c); });
            const bool one = ! byName && std::any_of (chans->begin(), chans->end(), [&] (auto& c) { return catOf (c) == cat && heard (c); });
            for (auto& c : *chans)
                if (catOf (c) == cat && (byName ? called (c) : ! one || heard (c)))
                {
                    addOnce (c);
                    found = true;
                }
            if (found)
                break;
        }
        if (! found && r.missing.isEmpty())
        {
            r.missing = k.sound;
            // ("a cowbell" isn't any percussion)
            const auto named = word.trimCharactersAtEnd ("s").trim();
            // (looking through the library takes a while, and a message asks this dozens of times: once per word is enough)
            static std::map<String, String> looked; // (message thread only)
            auto it = looked.find (word);
            if (it == looked.end())
            {
                String id;
                for (auto* s : model::SoundCatalog::builtIn().search (word, 12, model::SoundNature::all))
                    if (String (k.sound) != "bass" && String (k.sound) != "lead" && k.cats.contains (s->cat) && s->name.equalsIgnoreCase (named))
                        id = s->id;
                it = looked.emplace (word, id).first;
            }
            if (it->second.isNotEmpty())
                r.missing = it->second;
        }
    }
    if (has (t, L"\\b(vocals?|voices?|singing|vox)\\b"))
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "vocal")
                addOnce (c);
    if (r.list.empty() && r.missing.isEmpty() && has (t, L"\\b(vocals?|voices?|singing)\\b"))
        r.missing = "vocal";
    if (has (t, drumsRe))
    {
        const bool only = r.list.empty();
        for (auto& c : *chans)
            if (drumCats().contains (catOf (c)))
                addOnce (c);
        r.drums = only && ! r.list.empty();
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
    return replaced (t, L"\\b(the|my|a|an|some|both|on|to|of|for|in|with|and|vocals?|voice|channel|track|sound|master|song|mix|it|that|this)\\b", L" ").trim();
}

// a sound of the library by a description ("a real piano", "dark pad"); empty: none like that
String soundFor (const String& what)
{
    auto q = replaced (what.toLowerCase(), L"\\b(an?|the|some|my|of|kind|sort|nice|good|cool|new|another|more|little|sounds?|instruments?|channels?|tracks?|one|please|called|for|me|in|to|here|there|well|that|this|it|them|those|these|something|anything)\\b", L" ");
    const bool organic = has (q, L"\\b(real|live|acoustic|organic|natural|recorded|human)\\b");
    const bool synthetic = has (q, L"\\b(synthetic|electronic|digital|fake)\\b");
    q = replaced (q, L"\\b(real|live|acoustic|organic|natural|recorded|human|synthetic|electronic|digital|fake)\\b", L" ");
    q = replaced (q, L"\\bsaxophones?\\b", L"sax").trim();
    if (q.length() < 2)
        return {};
    const auto& cat = model::SoundCatalog::builtIn();
    if (! synthetic && has (q, L"^(grand )?pianos?$") && cat.contains ("real-grand"))
        return "real-grand";
    if (has (q, L"^synth(esi[sz]er)?s?$"))
        q = "lead";
    if (organic || synthetic)
        if (const auto r = cat.search (q, 1, organic ? model::SoundNature::organic : model::SoundNature::synthetic); ! r.empty())
            return r.front()->id;
    static std::map<String, String> found; // (message thread only)
    const auto it = found.find (q);
    return it != found.end() ? it->second : found.emplace (q, model::findSound (q)).first->second;
}
String soundNameOf (const String& id)
{
    const auto* s = model::SoundCatalog::builtIn().find (id);
    return s != nullptr ? s->name : id;
}

// ---------------------------------------------------------------------------
void Reply::act (std::initializer_list<std::pair<const char*, juce::var>> f)
{
    auto o = js::object();
    for (auto& [k, v] : f)
        js::set (o, k, v);
    acts.add (o);
}

double Context::value (const juce::var& ch, const char* key, double dflt)
{
    if (const auto it = now.find (idOf (ch) + "." + key); it != now.end())
        return it->second;
    const auto from = model::isMixKey (key) ? model::mixOf (S, model::stripIn (S, idOf (ch))) : ch; // (as the open pattern hears it)
    const auto v = js::get (from.isObject() ? from : ch, key);
    return js::isNullish (v) ? dflt : js::toNumber (v);
}
Targets Context::resolve (const String& t, bool orSelected)
{
    if (instead)
        return *instead;
    if (has (t, L"\\b(the rest|the others?|the other (channels?|sounds?|instruments?|tracks?|ones))\\b"))
    {
        // "solo the lead and turn the rest down": all but what was named before
        const auto& but = last.empty() ? earlier : last;
        auto all = targetsIn ("everything", S);
        std::erase_if (all.list, [&but] (auto& c) { return std::find (but.begin(), but.end(), idOf (c)) != but.end(); });
        all.but = but.empty() ? String() : "that";
        return all;
    }
    auto r = targetsIn (t, S);
    if (r.any() || r.missing.isNotEmpty())
        return r;
    // "add a flute and a violin, make them quieter": both (when they are what this is about)
    if (group.size() > 1 && has (t, L"\\b(them|these|those|both)\\b") && std::all_of (last.begin(), last.end(), [this] (auto& id) { return std::find (group.begin(), group.end(), id) != group.end(); }))
    {
        for (auto& id : group)
            if (const auto c = model::chan (S, id); js::truthy (c))
                r.list.push_back (c);
        return r;
    }
    const auto from = ! last.empty() ? last : has (t, itRe) ? earlier : std::vector<String>();
    for (auto& id : from)
        if (const auto c = model::chan (S, id); js::truthy (c))
            r.list.push_back (c);
    if (from.empty() && (orSelected || has (t, itRe)))
        if (const auto c = model::chan (S, js::get (S, "sel")); js::truthy (c))
            r.list.push_back (c);
    return r;
}
void Context::about (const Targets& t)
{
    last.clear();
    for (auto& c : t.list)
        last.push_back (idOf (c));
}

double amountOf (const String& t)
{
    if (has (t, L"\\b(a lot|lots|much|way|really|super|tons|heaps|very|massively?|loads|huge|far|completely|hella|heavily|drastically|significantly|a ton|a bunch|crazy|insanely|extremely|tremendously|a whole lot|big time)\\b"))
        return 2;
    if (has (t, L"\\b(slight(ly)?|a (little|tiny)? ?(bit|touch|tad|hair)|a little|tiny|subtle|subtly|gently|somewhat|barely|lightly|a smidge|a notch|kinda|kind of|a pinch|a dash|a sprinkle)\\b"))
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
} // namespace bb::assistant::words
