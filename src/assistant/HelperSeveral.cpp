#include "assistant/HelperSeveral.h"

#include "assistant/HelperCommands.h"
#include "assistant/HelperStyles.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <map>

namespace bb::assistant
{
using namespace words;
using juce::String;
using juce::StringArray;

namespace
{
// the kinds of channel people name
#define KIND L"(?:kick|snare|clap|rim|shaker|tom|cymbal|crash|ride|cowbell|(?:closed |open |hi.?)?hat|808|bass ?line|bass|pad|chord|lead|melody|synth|piano|guitar|string|bell|arp|pluck|vocal|drum|perc|percussion)s?"
const std::wstring kindName = KIND;
constexpr auto themRe = L"\\b(them|these|those|they|it|all (\\d+ )?of (them|these|those)|every ?one(?: of them)?|each(?: one)?(?: of them)?|the (\\d+ )?new (ones?|sounds?|channels?)|(these|those|the) (\\d+ )?(sounds?|samples?|channels?|ones))\\b";

StringArray playing (const juce::var& S)
{
    StringArray out;
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            out.add (js::get (c, "type").toString());
    return out;
}

void shuffle (StringArray& list, juce::Random& rnd)
{
    for (int i = list.size() - 1; i > 0; --i)
        list.strings.swap (i, rnd.nextInt (i + 1));
}

// `n` sounds of a kind, all different and none that the project has: "snares", "dark pads", "shakers"
StringArray soundsOf (const String& what, int n, const juce::var& S, juce::Random& rnd)
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto there = playing (S);
    static const juce::var nothing = []
    {
        auto p = model::blank (16, 120);
        js::set (p, "channels", juce::Array<juce::var>());
        return p;
    }();
    const auto kind = targetsIn (what, nothing).missing; // (what the word is for, whatever the project has)
    const auto more = besidesNames (what, nothing);
    const auto first = cat.contains (kind) && kind != "vocal" ? kind : soundFor (what);
    const auto* s = cat.find (first);
    if (s == nullptr)
        return {};
    StringArray out;
    const auto take = [&] (const String& id)
    {
        if (out.size() < n && ! there.contains (id))
            out.addIfNotAlreadyThere (id);
    };
    const auto inCat = cat.inCategory (s->cat);
    // (one named instrument, "a piano": the one it always is; a "lead" can be any)
    if (n == 1 && s->kind != "drum" && ! has (what, L"\\b(bass|lead|synth|pad|pluck)s?\\b"))
        take (soundFor (what));
    if (more.isNotEmpty() || kind.isEmpty() || what.trim().containsChar (' ')) // ("5 dark pads": the ones that are dark first)
        for (auto* x : cat.search (what, 40))
            if (x->cat == s->cat)
                take (x->id);
    // named after it ("shaker" among the percussion), the ones that suit a genre before the rest
    const auto noun = plain (what).fromLastOccurrenceOf (" ", false, false).trimCharactersAtEnd ("s");
    const auto named = [&] (const String& id) { const auto* x = cat.find (id); return x != nullptr && noun.length() > 2 && plain (x->name).contains (noun); };
    for (const bool byName : { true, false })
    {
        if (! byName && ! plain (s->cat).startsWith (noun) && ! out.isEmpty() && noun.length() > 2 && std::count_if (inCat.begin(), inCat.end(), [&] (auto* x) { return named (x->id); }) > 2)
            break; // (enough shakers to choose from: no cowbells)
        auto good = goodSounds (s->cat);
        shuffle (good, rnd);
        StringArray rest;
        for (auto* x : inCat)
            rest.add (x->id);
        shuffle (rest, rnd);
        for (auto* list : { &good, &rest })
            for (auto& id : *list)
                if (! byName || named (id))
                    take (id);
    }
    return out;
}

// What the i-th of several alike plays, two bars, so that each has a place of its own (x: loud, o: soft, 1-9 between)
String partOf (const String& role, int i)
{
    static const std::map<String, StringArray> parts {
        { "snare", { "----x-------x-------x-------x---", "-------o-o-------------o-o------", "-----------------------------579", "--------------7-----------5-----", "-----------4-------4------------", "--5---------------5-------------" } },
        { "kick", { "x---------x-----x---------x-----", "------x---------------x-------x-", "---5---------------5------------", "-------------6---------------6--", "--------7---------------7-------" } },
        { "hat", { "x-o-x-o-x-o-x-o-x-o-x-o-x-o-x-o-", "-3---3-3-3---3---3---3-3-3---3--", "---5-----------5---5------------", "-----------4---------------4-4-4", "-------3---------------3--------" } },
        { "openhat", { "--x---x---x---x---x---x---x---x-", "-------5---------------5--------", "---------------6---------------6", "-----------4---------------4----" } },
        { "tom", { "x--x------------x-------x-------", "------x---x-----------x--x------", "------------x-x-----------x-----", "---------------------------x-x--", "------------------------------xx" } },
        { "crash", { "x-------------------------------", "----------------x---------------", "------------------------7-------", "--------7-----------------------" } },
        { "shaker", { "x--5--x--5--x-5-x--5--x--5--x-5-", "--6---6-------6---6---6-------6-", "----7------7--------7------7--7-", "-5-------5-------5-------5------", "--------6--6------------6--6----" } },
    };
    auto it = parts.find (role == "clap" || role == "rim" ? "snare" : role);
    if (it == parts.end())
        it = parts.find ("shaker");
    if (i < it->second.size())
        return it->second[i];
    // more than there are parts for: places in between
    String s = String::repeatedString ("-", 32);
    for (int k = 0; k < 3; ++k)
        s = s.replaceSection (((i * 5 + k * 11) % 32), 1, "5");
    return s;
}

String listed (StringArray n)
{
    if (n.size() < 2)
        return n.joinIntoString ({});
    const auto last = n[n.size() - 1];
    n.remove (n.size() - 1);
    return n.joinIntoString (", ") + " and " + last;
}
String replacedAnyCase (const String& s, const wchar_t* re, const wchar_t* by)
{
    static std::map<const wchar_t*, std::wregex> made; // (message thread only; the patterns are all literals)
    auto it = made.find (re);
    if (it == made.end())
        it = made.emplace (re, std::wregex (re, std::regex::ECMAScript | std::regex::icase)).first;
    return String (std::regex_replace (std::wstring (s.toWideCharPointer()), it->second, std::wstring (by)).c_str());
}
String capital (const String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

bool plays (const juce::var& pat, const String& id)
{
    const auto cell = js::get (js::get (pat, "data"), id);
    const auto* st = js::get (cell, "steps").getArray();
    return js::get (cell, "notes").size() > 0 || (st != nullptr && std::any_of (st->begin(), st->end(), [] (auto& v) { return js::toNumber (v) > 0; }));
}

// the hits of some drums dealt out one by one: each time another sound
void takeTurns (const std::vector<juce::var>& list, const String& how, const juce::var& pat, Reply& r)
{
    const int len = std::max (16, static_cast<int> (js::toNumber (pat, "len")));
    std::vector<int> hits;
    const auto every = stepsIn (how);
    for (int i = 0; i < len; ++i)
        if (every ? every->first[i % 16] == 'x' : std::any_of (list.begin(), list.end(), [&] (auto& c)
            {
                const auto* st = js::get (js::get (js::get (pat, "data"), idOf (c)), "steps").getArray();
                return st != nullptr && i < st->size() && js::toNumber (st->getReference (i)) > 0;
            }))
            hits.push_back (i);
    const bool back = list.size() < 3 && std::all_of (list.begin(), list.end(), [] (auto& c) { return StringArray { "snare", "clap", "rim" }.contains (roleOf (catOf (c))); });
    if (hits.size() < list.size()) // (nothing to deal out yet: the beats)
    {
        hits.clear();
        for (int i = back ? 4 : 0; i < len; i += back ? 8 : list.size() > static_cast<size_t> (len / 4) ? 2 : 4)
            hits.push_back (i);
    }
    StringArray names;
    for (size_t k = 0; k < list.size(); ++k)
    {
        auto steps = String::repeatedString ("-", len);
        for (size_t h = k; h < hits.size(); h += list.size())
            steps = steps.replaceSection (hits[h], 1, "x");
        r.act ({ { "do", "steps" }, { "channel", idOf (list[k]) }, { "steps", steps } });
        names.add ("the " + nameOf (list[k]));
    }
    r.act ({ { "do", "open" }, { "window", "rack" } });
    r.say.add (capital (names.size() > 3 ? "the " + String (names.size()) + " sounds" : listed (names)) + " take turns now: each hit is another sound. Press Space to hear it.");
}
} // namespace

String withPatternLast (const String& text)
{
    // "make a pattern using 3 different claps", "a rhythm with a couple of toms"
    static constexpr auto re = L"^(?:(?:make|create|write|build|do|add|give me|cook up|start|generate|program|i want|i need|get me)\\s+)?(?:me\\s+)?(?:an?|the|another|some)\\s+((?:new\\s+)?(?:\\w+\\s+)?(?:pattern|rhythm|groove|fill|loop))\\s+"
                               L"(?:with|using|from|out of|made (?:of|from|with)|that (?:has|uses)|of)\\s+((?:only |just )?(?:\\d+|a couple(?: of)?|a few|several|multiple|various|some different)\\s+(?!bars?\\b|beats?\\b|steps?\\b|notes?\\b|hits?\\b|chords?\\b).+?)"
                               L"((?:\\s+(?:that|which)\\s+.*)?)$";
    const auto m = match (text, re);
    if (m.isEmpty())
        return text;
    return "add " + m[2] + " and make a " + (has (m[3], L"\\bfills?\\b") && ! has (m[1], L"\\bfill\\b") ? String ("fill") : m[1].trim()) + " with them";
}

bool severalCommand (const String& t, Context& cx, Reply& r, const Writer& w)
{
    const auto& S = cx.S;
    // --- several new sounds
    if (const auto m = match (t, L"^(?:add|insert|include|introduce|bring in|put in|put|throw in|stick|drop in|load up|load|get me|get|give me|find me|find|pick|choose|i need|i want|need|want|use|try|grab|make)\\s+(?:in\\s+|me\\s+)*(?:another\\s+|the\\s+|like\\s+|about\\s+|only\\s+|just\\s+)*"
                                 L"(\\d{1,2}|a couple(?: of)?|a few|several|multiple|various|a bunch of|some different|different)\\s+(.+)$");
        ! m.isEmpty())
    {
        auto what = replaced (m[2], L"\\b(to|on|in|into|from|for) (the |this |my |a )?(whole )?(song|beat|project|rack|channel rack|mix|track|pattern|library|browser|new channels?|own channels?)\\b.*$", L" ");
        what = replaced (what, L"\\b(kick|bass|snare|steel|log|tom) ?drums?\\b", L"$1");
        what = replaced (what, L"^(?:(?:more|new|different|differing|unique|random|various|other|separate|extra|additional|cool|nice|good|great|kinds? of|types? of|sorts? of|distinct|interesting|of the|of)\\s+)+", L"");
        what = replaced (what, L"\\s+(?:sounds?|samples?|channels?|instruments?|variations?|one.?shots?)$|\\s+(?:(?:that|which) )?(?:all |each )?(?:(?:are|sound) )?(?:all )?(?:different|too|as well|please)$|\\s+to (?:choose|pick) from.*$", L"").trim();
        int n = m[1].getIntValue();
        if (n == 0)
            n = m[1].startsWith ("a couple") ? 2 : m[1] == "several" ? 4 : m[1] == "a bunch of" ? 5 : 3;
        const bool sound = has (what, L"\\w") && ! has (what, L"\\b(bars?|beats?|steps?|notes?|hits?|octaves?|semi.?tones?|bpm|db|percent|seconds?|times?|patterns?|chords?|melod(y|ies)|bass ?lines?|sections?|verses?|chorus(es)?|drops?|intros?|outros?|rolls?|fills?|"
                                                            L"reverb|delay|swing|at|on|before|after|between|every|louder|quieter|and|drums|songs?|loops?|ideas?|options?|minutes?|parts?|layers?|voices|harmon(y|ies))\\b");
        if (n > 1 && sound && StringArray::fromTokens (what, " ", "").size() <= 4)
        {
            const int asked = n;
            n = std::min (n, 16);
            const auto ids = soundsOf (what, n, S, w.rnd);
            if (! ids.isEmpty())
            {
                StringArray names;
                for (auto& id : ids)
                {
                    r.act ({ { "do", "addChannel" }, { "sound", id } });
                    names.add (soundNameOf (id));
                }
                r.act ({ { "do", "open" }, { "window", "rack" } });
                r.say.add ("Added " + String (ids.size()) + (ids.size() == 1 ? " sound: " : " different sounds: ") + listed (names) + "." + (ids.size() < n ? " There are no more of that kind." : asked > n ? " That's as many as I add at once." : ""));
                return true;
            }
        }
    }
    const auto group = [&] (const String& who) -> std::vector<juce::var>
    {
        std::vector<juce::var> list;
        if (cx.instead)
            return cx.instead->list;
        if (has (who, themRe))
        {
            for (auto& id : cx.group.size() > 1 ? cx.group : ! cx.last.empty() ? cx.last : cx.earlier)
                if (const auto c = model::chan (S, id); js::truthy (c))
                    list.push_back (c);
            return list;
        }
        const auto tg = targetsIn (who, S);
        return tg.all || tg.drums || ! besidesNames (who, S).isEmpty() ? list : tg.list;
    };
    // --- one after the other: "let them take turns", "alternate the claps with the snare", "put them on different beats"
    if (has (t, L"\\b(alternat\\w+|take turns|taking turns|trade off|switch(ing)? between|swap(ping)? between|back and forth|one after (the other|another)|(on|at) (different|separate|their own) (beats?|steps?|spots?|places?|times?|hits?))\\b")
        && ! has (t, L"\\b(song|playlist|bar \\d+|left|right|pan|sides?|chords?|octaves?|in (the )?(verse|chorus))\\b"))
    {
        auto who = replaced (t, L"\\b(make|let|have|put|play|hit|alternat\\w+|(take|taking) turns|trade off|(switch|swap)(ing|ping)? between|back and forth|one after (the other|another)|(on|at) (different|separate|their own) \\w+|so (that )?|each|every (beat|step)|both|between|with|on|the|and|all)\\b", L" ").trim();
        auto list = has (t, themRe) ? group (t) : std::vector<juce::var>();
        for (auto& c : targetsIn (who, S).list)
            if (std::none_of (list.begin(), list.end(), [&] (auto& x) { return idOf (x) == idOf (c); }))
                list.push_back (c);
        const bool drums = std::all_of (list.begin(), list.end(), [] (auto& c) { return drumCats().contains (catOf (c)); });
        if (list.size() > 1 && list.size() <= 16 && drums)
        {
            takeTurns (list, t, model::curPat (S), r);
            cx.last.clear();
            for (auto& c : list)
                cx.last.push_back (idOf (c));
            return true;
        }
    }
    // --- one left, one right
    if (has (t, L"^spread .*\\bleft to right\\b"))
        if (const auto list = group (t); list.size() > 1)
        {
            const auto n = static_cast<int> (list.size());
            for (int i = 0; i < n; ++i)
                r.act ({ { "do", "mix" }, { "channel", idOf (list[static_cast<size_t> (i)]) }, { "pan", n == 2 ? (i == 0 ? -.5 : .5) : std::round ((i * 2.0 / (n - 1) - 1) * 50) / 100 } });
            r.say.add ("Spread " + String (n == 2 ? "both" : "the " + String (n)) + " from left to right: " + nameOf (list.front()) + " is on the left, " + nameOf (list.back()) + " on the right.");
            return true;
        }
    // --- a pattern for them
    if (const auto m = match (t, L"^(?:make|create|write|build|do|add|give me|give|cook up|program|generate|compose|start|come up with|put|lay down)\\s+(?:me\\s+|up\\s+)?(?:an?\\s+|the\\s+|some\\s+|another\\s+)?((?:\\w+\\s+){0,3}?)(patterns?|beats?|rhythms?|grooves?|fills?|loops?|parts?|chords?|chord progression|progression|melod(?:y|ies)|bass ?line|"
                                 L"something|steps|hits|notes)\\s*(?:.*?\\s)??(?:for|with|using|out of|from|on|of|that uses?|where|to)\\s+(?:all\\s+|both\\s+|each\\s+)?(.+)$");
        ! m.isEmpty())
    {
        const auto who = m[3];
        const auto list = group (who);
        const auto what = m[2];
        const bool them = has (who, themRe);
        if (list.empty() || (list.size() < 2 && ! them) || (! them && ! has (what, L"^(pattern|rhythm|groove|fill)")) || (them && has (who, L"\\b(it)\\b") && list.size() < 2))
            return false;
        const auto cur = model::curPat (S);
        const auto style = w.groove (m[1] + " " + t);
        const bool fill = has (what, L"^fill") || has (m[1], L"\\bfill\\b"), tonal = has (what, L"^(chord|progression|melod|bass)");
        // the open pattern when it is still empty, else a new one
        bool empty = js::truthy (cur);
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                empty = empty && ! plays (cur, idOf (c));
        StringArray names, kinds;
        for (auto& c : list)
        {
            names.add (nameOf (c));
            kinds.addIfNotAlreadyThere (catOf (c));
        }
        const int len = 32;
        const auto title = kinds.size() == 1 ? kinds[0] + (fill ? " fill" : "") : style ? style->name : String (fill ? "Fill" : "New beat");
        if (empty)
            r.act ({ { "do", "patternLength" }, { "length", len } });
        else
            r.act ({ { "do", "newPattern" }, { "name", title }, { "length", len } });
        std::map<String, int> seen;
        juce::var chordNotes;
        int k = 0;
        for (auto& c : list)
        {
            const auto cat = catOf (c), role = roleOf (cat);
            const int i = seen[role]++;
            if (drumCats().contains (cat) && ! tonal)
            {
                auto steps = partOf (role, i);
                if (fill) // dealt out over the end of the second bar, closer and closer
                {
                    static const std::vector<int> at { 16, 20, 22, 24, 26, 27, 28, 29, 30, 31 };
                    steps = String::repeatedString ("-", len);
                    for (size_t h = 0; h < at.size(); ++h)
                        if (static_cast<int> (h) * static_cast<int> (list.size()) / static_cast<int> (at.size()) == k)
                            steps = steps.replaceSection (at[h], 1, "x");
                }
                else if (i == 0 && (style || kinds.size() > 1)) // (a kick, a snare and hats: a groove they share)
                {
                    const auto g = style ? style : w.groove ({});
                    if (g)
                        for (auto& [s, st] : g->parts)
                            if (s == role || (role == "snare" && s == "clap") || (role == "clap" && s == "snare"))
                            {
                                steps = String::repeatedString (st, (len + 15) / 16).substring (0, len);
                                break;
                            }
                }
                r.act ({ { "do", "steps" }, { "channel", idOf (c) }, { "steps", steps } });
            }
            else
            {
                const String part = has (what, L"^(chord|progression)") ? "chords" : has (what, L"^bass") ? "bass" : has (what, L"^melod") ? "melody" : role == "chords" ? (i == 0 ? "chords" : "arp") : role == "bass" ? "bass" : i == 0 ? "melody" : "arp";
                if (part == "chords" && js::truthy (chordNotes)) // (the same chords on each: layers)
                    r.act ({ { "do", "notes" }, { "channel", idOf (c) }, { "notes", js::deepCopy (chordNotes) } });
                else
                {
                    const auto key = songKey (S);
                    const juce::var notes = w.notes (part, m[1] + " in " + model::noteNames()[static_cast<size_t> (key.root)] + " " + key.scale, S, len);
                    if (part == "chords")
                        chordNotes = notes;
                    r.act ({ { "do", "notes" }, { "channel", idOf (c) }, { "notes", notes } });
                }
            }
            ++k;
        }
        r.act ({ { "do", "mode" }, { "value", "pattern" } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("Made a " + String (fill ? "fill" : tonal ? "part" : "pattern") + " for " + (names.size() > 4 ? "the " + String (names.size()) + " sounds" : listed (names)) + (empty ? ", 2 bars" : ", 2 bars, in the new pattern \"" + title + "\"")
                   + (list.size() > 1 && ! tonal ? ": each has its own place in it." : ".") + " Press Space to hear it, or say \"again\" for another.");
        cx.last.clear();
        for (auto& c : list)
            cx.last.push_back (idOf (c));
        return true;
    }
    return false;
}

String plainer (const String& message)
{
    auto text = message;
    // (typed in a hurry: words too short for the spelling check, or too close to others)
    for (auto& [re, by] : std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> { { L"\\b(?:trun|tunr|turm|tuen) (?=(?:up|down|on|off|the|it|my)\\b)", L"turn " }, { L"\\b(?:mak|maek|mkae|amke) (?=\\w)", L"make " }, { L"^(ok |so |and )?(?:ad|dad|aad) (?=(?:an?|some|the|more|\\w+ \\w+)\\b)", L"add " },
                                                                                              { L"\\bsum (?=(?:more |extra )?(?:swing|reverb|delay|echo|drums?|bass|bells?|chords?|snares?|claps?|hats?|percussion|strings|pads?)\\b)", L"some " }, { L"\\bteh\\b", L"the" }, { L"\\b(?:adn|nad|an) (?=(?:make|turn|add|put|then)\\b)", L"and " } })
        text = replacedAnyCase (text, re, by);
    // (two whys are two complaints; one may be a real question)
    if (const auto l = text.toLowerCase(); has (l, L"\\bwhy\\b.*\\bwhy\\b"))
        text = replacedAnyCase (text, L"\\bwhy (?:is|are|does|do) (the|my) (\\w+(?: hats?)?) (?=(?:so|too|way|ring|ringing|hiding|buried|lost|always|sound|sounding)\\b)", L"$1 $2 is ").replaceCharacter ('?', '.');
    for (auto& [re, by] : std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> {
             // (what isn't to be made is no request)
             { L"[,.;]?\\s*\\b(?:and |but )?(?:please )?(?:no (?:patterns?|notes?|beats?|melod(?:y|ies)|rhythms?)(?: \\w+)?(?: needed| yet| for now| please)|(?:don'?t|do not|dont|no need to) (?:make|write|add|put|create|give)\\s?(?:me |them )?(?:any |a |the )?(?:patterns?|notes?|beats?|melod(?:y|ies)|rhythms?|steps?|anything)(?: \\w+){0,2}?(?: yet| for now| please| with (?:it|them)))\\b", L"" },
             { L"[,.]? ?(?:and |if you could,? )?(?:that|it|this) would be (?:really |so |very )?(?:great|nice|cool|awesome|amazing|sick|perfect|lovely)(?=[,.!]|$)", L"" },
             // ("while also making the lead brighter and getting rid of the swing")
             { L"\\b(?:while|and)(?: also| then)? making\\b", L"and make" }, { L"\\b(?:while|and)(?: also| then)? (?:getting rid of|removing|taking out)\\b", L"and remove" }, { L"\\b(?:while|and)(?: also| then)? turning\\b", L"and turn" },
             { L"\\b(?:while|and)(?: also| then)? (add|putt|giv|mut|chang|rais|lower|bring|pann)ing\\b", L"and $1ing" },
             { L"\\band adding\\b", L"and add" }, { L"\\band putting\\b", L"and put" }, { L"\\band giving\\b", L"and give" }, { L"\\band muting\\b", L"and mute" }, { L"\\band changing\\b", L"and change" }, { L"\\band raising\\b", L"and raise" },
             { L"\\band lowering\\b", L"and lower" }, { L"\\band bringing\\b", L"and bring" }, { L"\\band panning\\b", L"and pan" },
             { L"\\bput ((?:the |my )?" KIND L") (?:(?:a (?:little|bit)|more|further|slightly|over|hard) )*(?:to|on|towards?) the (left|right)\\b", L"pan $1 to the $2" },
             { L"\\b(?:add |put |use )?(an? (" KIND L")) on (?:beats? )?(\\d(?:(?:,| and| &) ?\\d)*) (?:instead of|in place of) ((?:the |my )?" KIND L")\\b", L"swap $4 for $1, put the $2 on beats $3" },
             { L"\\bturn ((?:the |my )?" KIND L" and (?:the |my )?" KIND L") (up|down)\\b", L"turn $2 $1" }, { L"\\b(?:press|hit|push) play\\b", L"play it" },
             { L"\\bfade (?:the (?:whole )?(?:song|track|beat|music)|it|everything) out(?: (?:at|towards?|near|over) the (?:very )?end)?\\b", L"fade out at the end" },
             { L"\\b(?:add|put|give) (?:(?:some|more|a bit of|a little) )*(reverb|delay|echo|distortion|drive|width) and (?:(?:some|more|a bit of|a little) )*(reverb|delay|echo|distortion|drive|width) (?:to|on) (?:the |my )?(" KIND L")\\b", L"add $1 to the $3, add $2 to the $3" },
             // (what it's for: "so i can compare them")
             { L",? so (?:that )?(?:i|we|you|they|people) (?:can|could) [^,.;]*?(?=[,.;]|\\s+and (?:then )?(?:put|make|write|add|turn|set|mute|give|play|also)\\b|$)", L"" },
             { L"\\b(?:let me|lemme|i want to|let'?s) (?:hear|listen to) (?:it|that|this|the (?:beat|song|result|loop)|how (?:it|that|this) sounds)(?: back| again| now)*(?=[.!]*$)", L"play it" },
             { L",? something (?:\\w+ )?\\w+(?=, and)", L"" }, { L"\\bfor all (?:3|4|5|6|three|four|five|six)(?: of (?:them|these|those))?\\b", L"for them" },
             { L"^more (?:percussion|instruments|sounds|drums)(?: please)?, (?:maybe |like |say |perhaps )?(?=(?:an?|some) )", L"add " },
             { L"\\b(?:some|a few) (?:more |new |extra )*(?:percussion|instruments|sounds|drums|stuff)(?: please)?(?:,|:| like| such as)+ (?:maybe |like |say |perhaps |such as )?(?=(?:an?|some|2|3|two|three) )", L"" },
             { L"\\b(?:some|any) (?:kind|sort|type) of (?:an? )?", L"some " }, { L"\\b(an? )(?:second|2nd|extra|additional|further) (?=(?:\\w+ )?(?:kick|snare|clap|hat|hi.?hat|shaker|tom|bass|808|pad|lead|synth|piano|bell|guitar|pluck|flute|violin)\\b(?! ?(?:pattern|line|part|beat|loop|melody)))", L"another " },
             { L"\\b(another|an?) (?:new )?(\\w+) (?:that|which) (?:sounds|is|feels) (?:a (?:bit|little) |much |really |more )?(\\w+)\\b", L"$1 $3 $2" },
             { L",? with (an?|some) ((?:\\w+ ){0,2}?(?:pattern|rhythm|groove|melody))(?: that [^,.]*)?$(?!\\n)", L", then make $1 $2 for them" },
             { L"\\b(?:put|write|play) (?:the same|an?|some) ((?:\\w+ ){0,2}?)(melody|pattern|rhythm|part|tune) (?:on|for|with) (?:every ?one|each(?: one)?|all|all of them)(?: of them)?\\b", L"make a $1$2 for them" },
             { L"\\b(?:have|let|make) (?:them|these|those|each(?: of them)?|all of them) (?:all )?play (?:an?|the same|some) ((?:\\w+ ){0,2}?)(?:tune|melody|song|riff)\\b", L"make a $1melody for them" },
             // (what is wrong, in the words the rest knows)
             { L"\\bwhy (?:is|are) (?:the|my) (" KIND L") so (\\w+),? and (?:is |are |why (?:is|are) )?(?:the|my) (" KIND L") so (\\w+)\\b", L"the $1 is too $2, and the $3 is too $4" },
             { L"\\b(?:the|that|all (?:the|that)) (reverb|echo|delay|distortion) on (?:the|my) (" KIND L") (?:makes? (?:a|it a|everything a) mess|is (?:a mess|messy|too much|annoying|distracting|overkill)|gets? (?:messy|annoying)|muddies \\w+)\\b", L"less $1 on the $2" },
             { L"\\b(?:let'?s |we could |maybe |i'?ll |just )*try turning\\b", L"turn" }, { L"\\b(?:let'?s |we could |maybe |i'?ll |just )*try making\\b", L"make" }, { L"\\b(?:let'?s |we could |maybe |i'?ll |just )*try adding\\b", L"add" },
             { L"\\b(?:is |are |'s )?(?:hiding|hidden|buried|lost|drowned|drowning) (?:behind|under|underneath|beneath|in|by) (?:everything(?: else)?|the (?:mix|rest|other \\w+|drums|back(?:ground)?)|all(?: of)? (?:that|this|the \\w+))(?=[^\\w]|$)", L"is too quiet" },
             { L"\\btoo far (?:in the background|back|away|behind)\\b", L"too quiet" }, { L"\\b(?:much |way |a lot |far |a bit |a little )?louder than (?:(?:it|they) (?:should(?: be)?|needs?(?: to be)?|ought to be)|everything(?: else)?|the rest|all the \\w+)\\b", L"too loud" },
             { L"\\b(?:much |way |a lot |far |a bit |a little )?(?:quieter|softer) than (?:(?:it|they) (?:should(?: be)?|needs?(?: to be)?|ought to be)|everything(?: else)?|the rest|all the \\w+)\\b", L"too quiet" },
             { L"\\b(?:is|are|sounds?|feels?|seems?) (?:just )?(?:super|so|too|really|way too|bone) dry\\b", L"needs more reverb" }, { L"\\b(?:is |are |sounds? |feels? )?(?:so|too|way too|really) high.?pitched\\b(?: (?:that )?(?:it|they) sounds? like (?:an? )?\\w+)?", L"is too high pitched" },
             { L"\\b(?:has|have|got) (?:\\w+ )?(?:volume|level) to spare\\b", L"is too loud" },
             { L"\\b(?:just )?(?:rings?|booms?|goes|drags?|is ringing|are ringing|hums?|lasts?) (?:on and on|forever|for ?ever|for (?:so|too|way too) long|way too long|too long)(?: (?:and on|forever|for ever))*", L"is too long" },
             { L",? nothing (?:too|very|that) \\w+\\b", L"" }, { L"^((?:ok|okay|so|hey|yo|hi)[ ,]+)?i (?:need|want|would like) (an? (?:\\w+ ){0,3}(?:beat|track|song))\\b", L"make $2" },
             { L",?(?: and)? pan (?:one|1)(?: of them)?(?: hard)?(?: to the)? (left|right) and (?:one|1|the other(?: one)?|another(?: one)?)(?: hard)?(?: to the)? (?:left|right)\\b", L", then spread them from left to right" },
             { L"\\b(?:pan|spread|put|move) (them|these|those|both|the \\w+(?: hats)?)(?: hard)?(?: to the)? left and(?: to)?(?: the)? right\\b", L"spread $1 from left to right" },
             { L"\\bhalf a dozen\\b", L"6" }, { L"\\ba dozen\\b", L"12" }, { L"\\ba pair of\\b", L"2" },
             { L"\\blet (?:each|all|every one|both)?(?: of)? ?(?:them|these|those) play (?:something|a part)\\b|\\bhave (?:them|each(?: of them)?|all of them) play (?:something|a part)\\b", L"make a pattern for them" },
             { L"\\bgive (?:them|each(?: one)?(?: of (?:them|these|those))?|(?:these|those|both)(?: of them)?|all of them)(?: all| each| both)? (an?|some) ((?:\\w+ ){0,2}(?:rhythm|pattern|beat|groove|melody|part|fill|line))s?\\b", L"make $1 $2 for them" },
             { L",?\\s*\\b(?:and|plus|with)\\s+(an?|some) ((?:\\w+ ){0,2}?(?:rhythm|pattern|beat|groove|melody|part|fill|line)) for (?:them all|all of them|each(?: one)?(?: of them)?|them|both)\\b", L", then make $1 $2 for them" },
             { L"\\b(?:the )?(\\w+(?: hat)?)(?: is)? (?:at|to) (\\d+) ?(?:%|percent)(?=,| and| ?$|\\.)", L"the $1 at $2%" },
             { L"(\\d%),? (?:and )?the (\\w+(?: hat)?) at (\\d+)%", L"$1, put the $2 at $3%" }, { L"(\\d%),? (?:and )?the (\\w+(?: hat)?) at (\\d+)%", L"$1, put the $2 at $3%" },
             { L"\\b(?:make|turn) (?:it |this |that )?(?:into )?an? (?:full|whole|complete|proper|real) (?:song|track)(?: out)? (?:of|from|with) (?:this|it|that|what i have|these)\\b", L"arrange this into a full song" },
             { L"\\b(?:find|get|give) me (?:another|a different|a better|a new) (?:1|one)\\b", L"change its sound" },
             { L"\\bchange (its|the \\w+(?:'s)?|their) sound to (?:something|sth) (?:like|more like|closer to)\\b", L"change $1 sound to" }, { L"\\bchange the (\\w+(?: hat)?)'s sound to\\b", L"change the $1 to" },
             { L"\\b(?:delete|remove|get rid of|ditch|lose|scrap|take out) (it|that|the \\w+(?: hat)?),? (?:and |then )?(?:put|add|use|try|get me|give me)(?: in)? (?:an? |some |the )?((?:\\w+ ){0,2}?\\w+)(?: in| there| in there| in its place)?(?: instead)\\b", L"swap $1 for $2" },
             { L"\\b(?:add|give (?:it|the \\w+)) (?:an? )?(?:bit|little|touch|little bit|tiny bit|some|more)(?: of| more)? swing(?: (?:to|on|in) (?:it|(?:the|this|my) \\w+))?\\b", L"add more swing" },
             { L"\\b(?:take|remove|get rid of|turn off|kill|lose|cut|drop|strip) (?:all |all of )?(?:the |its |their )?(reverb|delay|echo|distortion) (?:off|from|out of|off of)(?: of)? ", L"no $1 on " },
             { L"\\b(?:take away|remove|delete|get rid of|wipe) (?:the )?((?:kick|snare|clap|rim|shaker|tom|(?:closed |open |hi.?)?hat)s?)(?:'s)? (?:pattern|steps|hits)\\b", L"clear the $1" },
             { L"\\b(?:no ?(?:body|one)|you) can(?:'?t|not)?(?: even| really| barely| hardly)? hear (?:that|the) (\\w+(?: hat)?)(?: at all)?\\b", L"the $1 is too quiet" },
             { L"\\b(?:add|put|throw|drop)(?: in)? (an? \\w+(?: \\w+)?) (?:where|when|right where|right when|as) (?:the|my) (?:drop|chorus|hook|verse|beat|song) (?:starts|hits|drops|comes in|begins|kicks in)\\b", L"add $1" } })
        text = replacedAnyCase (text, re, by);
    return text;
}

std::optional<LocalReply> listOfSounds (const String& text, const juce::var& S, juce::Random& rnd)
{
    const auto m = match (replaced (text.toLowerCase(), L"(?:[.!?, ]|\\b(?:please|pls|thanks|thank you)\\b)+$", L""), L"^(?:please |now |then |also )*(?:add|insert|include|introduce|bring in|put in|put|throw in|stick|drop in|load up|load|get me|give me|i need|i want|i would like|i'?d like|need|want|use|grab|get)\\s+(?:in\\s+|me\\s+)?(.+)$");
    if (m.isEmpty())
        return std::nullopt;
    auto rest = replaced (m[1], L"\\s+to (?:choose|pick) from\\b|\\s+to (?:go|fit|play|work) (?:along |together |well )?with .*$|\\s+(?:in|on|to) (?:this|it|here|that)$|\\s+(?:to|on|in|into) (?:the |this |my )?(?:whole )?(?:song|beat|project|rack|channel rack|mix|track|pattern)$|\\s+(?:added|too|as well|please|in there|in)$", L"");
    rest = replaced (rest, L"\\b(?:under|next to|on top of|behind|alongside|beside) (?:the|my|that) .*?(?=,|\\band\\b|\\bplus\\b|$)", L" ");
    rest = replaced (rest, L"(?:,| )\\s*(?:so (?:it|that|the|they|we|i)\\b|something (?:for|like|with)\\b|to (?:make|give|get)\\b|because\\b|for (?:a|an|the|that|some)\\b).*$", L"");
    rest = replaced (rest, L"\\s+(?:right |just |exactly )?(?:before|after|when|where|while) .*?(?=,|\\band an? |\\band some |$)", L" ");
    rest = replaced (rest, L"\\band also\\b", L"and");
    if (! rest.containsChar (',')) // ("violin cello and flute")
        if (const auto run = match (rest, L"^((?:violins?|violas?|cellos?|flutes?|trumpets?|trombones?|sax(?:ophones?)?|clarinets?|pianos?|organs?|harps?|guitars?|kicks?|snares?|claps?|hats?|shakers?|congas?|bongos?|tambourines?|cowbells?|strings|brass|bells?|choirs?|pads?|plucks?) )+(?:and )"); ! run.isEmpty())
            rest = replaced (run[0].upToLastOccurrenceOf ("and", false, false).trim(), L" ", L", ") + " and " + rest.substring (run[0].length());
    const auto items = StringArray::fromLines (replaced (rest, L"\\s*(?:,\\s*(?:and|plus)?|\\band\\b|\\bplus\\b|&|\\+)\\s*", L"\n"));
    if (items.size() < 2)
        return std::nullopt;
    LocalReply out;
    StringArray names;
    auto there = js::deepCopy (S);
    for (auto& item : items)
    {
        const auto i = match (item.trim(), L"^(?:(\\d{1,2}|a couple(?: of)?|a few|several|one more|1 more|some|another|an?|the|more)\\s+)?(?:(?:more|new|different|other|extra|nice|cool|good|real|proper)\\s+)*([a-z0-9' -]+?)(?:\\s+(?:sounds?|samples?|channels?|tracks?))?$");
        if (i.isEmpty() || (i[1].isEmpty() && ! has (text.toLowerCase(), L"\\b(add|insert|include|bring in|put in|throw in|load)\\b"))) // ("i want it straight and tight" names no sounds)
            return std::nullopt;
        const auto what = replaced (i[2].trim(), L"\\b(kick|bass|snare|steel|tom) ?drums?\\b", L"$1");
        if (StringArray::fromTokens (what, " ", "").size() > 3
            || has (what, L"\\b(beats?|grooves?|rhythms?|drums?|patterns?|chords?|progression|melod(y|ies)|bass ?lines?|riffs?|hooks?|songs?|loops?|fills?|reverb|delay|echo|swing|distortion|drive|width|eq|volume|compression|intro|outro|verse|chorus|drop|bridge|break ?down|notes?|steps?|hits?|"
                          L"bars?|it|them|that|this|louder|quieter|vocals?|energy|automation|fade|up|down|left|right|more|less|sidechain)\\b"))
            return std::nullopt;
        const int n = i[1].getIntValue() > 0 ? std::min (16, i[1].getIntValue()) : i[1].startsWith ("a couple") ? 2 : i[1] == "a few" ? 3 : i[1] == "several" ? 4 : 1;
        const auto ids = soundsOf (what, n, there, rnd);
        if (ids.isEmpty())
            return std::nullopt;
        for (auto& id : ids)
        {
            out.actions.add (js::obj ({ { "do", "addChannel" }, { "sound", id } }));
            names.add (soundNameOf (id));
            js::get (there, "channels").getArray()->add (js::obj ({ { "id", "new" + String (names.size()) }, { "type", id } }));
        }
    }
    out.actions.add (js::obj ({ { "do", "open" }, { "window", "rack" } }));
    out.say = "Added " + listed (names) + ".";
    return out;
}

namespace
{
// statements: what is wrong counts as well ("the kick booms on and on"), for messages that ask for nothing
Requests split (const String& message, const juce::var& S, bool statements)
{
    Requests out;
    const auto words = [] (const String& x) { return StringArray::fromTokens (x.trim(), " \n\t", "").size(); };
    if (words (message) < 6)
        return out;
    // what a request starts with
    static const std::wstring verb = L"(?:add|make|turn|set|mute|unmute|solo|pan|put|change|swap|replace|remove|delete|clear|write|create|give|raise|lower|boost|cut|tune|move|copy|build|arrange|shift|loop|double|halve|pitch|transpose|reduce|increase|bring|take|drop|speed|slow|bump|drag|"
                                     L"layer|crank|throw|insert|get rid of|get me|lose|kill|start|stop|play|fade|sidechain|duck|quantize|humanize|rename|reverse|use|let(?! me)|have|keep|leave|try|switch|generate|compose|push|pull|tighten|widen|brighten|darken|undo|repeat|extend|shorten|thin|finish|master|enable|disable|silence|bounce|"
                                     L"come up with|cook up|find|warm|soften|sharpen|spread|spice|program|randomize|open|close|hide|show|pick|load|hold|drown|no (?:reverb|delay|echo|distortion|swing)|slap|toss|stick|chuck|ditch|scrap|tame|simplify)";
    static const std::wstring polite = L"(?:(?:please|pls|plz|also|then|and|so|now|next|first|firstly|first of all|second|secondly|third|thirdly|finally|lastly|last|maybe|just|basically|afterwards|afterward|or|oh|ok|okay|hey|yo|well|too|but|after that|and after that|when that'?s done|once that'?s done|for the last thing|on top of that|"
                                       L"honestly|tbh|kinda|i think|i feel like|i guess|"
                                       L"(?:can|could|would|will) (?:you|u|ya|we)|i want (?:you|u) to|i'?d like (?:you|u) to|i would like (?:you|u) to|i need (?:you|u) to|i want to|i wanna|i'?d like to|(?:you|u) (?:can|could|should)|we should|we need to|let'?s|go ahead and|try to|remember to|don'?t forget to|help me|kindly|quickly)[ ,]+)*";
    static const std::wstring what = L"(?:an? |some |the )?(?:\\w+ ){0,2}?(?:melody|melodies|pattern|patterns|rhythm|rhythms|beat|groove|fill|bass ?line|chords|part|parts|line|lines)";
    static const std::wstring wish = L"(?:(?:i|we) (?:want|need|would like)\\b|i'?d (?:like|love)\\b|give me\\b|new " + what + L" for |" + what + L" (?:for|with) (?:them|each|all|those|these|both)\\b|(?:the |my )?" + kindName + L" (?:notes )?(?:(?:a (?:little|bit|lot|touch)(?: bit)?|much|way|slightly|more|further) )*(?:louder|quieter|softer|brighter|darker|wider|higher|lower|shorter|longer|tighter|punchier|an octave|to the (?:left|right)|up|down|muted|off|only on)\\b|"
                                     KIND L" on (?:every|all|beats?|\\d)|no " KIND L"|(?:the )?(?:tempo|bpm|speed) (?:at |to |of |should be )?\\d+|swing off|(?:some|more|less|no) (?:reverb|delay|echo|distortion|drive|swing)\\b|(?:the|my) (?:\\w+ ){1,3}?(?:is|are|'s|feels?|sounds?|seems?|needs?|should|shouldn'?t|could|has|have) )";
    static const std::wstring starts[] { polite + L"(?:" + verb + L"\\b|" + wish + L")",
                                         polite + L"(?:" + verb + L"\\b|" + wish + L"|(?:the |my |that |those )" + kindName + L" (?!as\\b)(?:\\w+s|isnt|isn't|just|keep|could|should|are|sound|feel|need)\\b)" };
    const auto n = static_cast<size_t> (statements ? 1 : 0);
    static const std::wregex begin[] { std::wregex (L"^" + starts[0], std::regex::ECMAScript | std::regex::icase), std::wregex (L"^" + starts[1], std::regex::ECMAScript | std::regex::icase) };
    const auto& begins = begin[n];
    static const std::wregex startsVerb (L"^" + polite + L"(?:" + verb + L"\\b|(?:i|we) (?:want|need|would like)\\b|i'?d (?:like|love)\\b|" + L"new " + what + L" for )", std::regex::ECMAScript | std::regex::icase);
    // where one may end: a full stop, "then", or a comma or "and" with a request after it
    static const std::wregex hard (L"\\s*(?:[;\\n]+|[.!?]+(?=\\s|$)|,?\\s*\\b(?:and then|then|after that|and after that|afterwards|and also|while you'?re at it|followed by)\\b,?|,\\s*also\\b,?)\\s*", std::regex::ECMAScript | std::regex::icase);
    static const std::wregex softly[] { std::wregex (L"\\s*(?:,\\s*(?:and\\s+|but\\s+|so\\s+)?|:\\s+|\\band\\s+|\\bbut\\s+|\\balso\\s+|\\bplus\\s+|\\bso\\s+)(?=" + starts[0] + L")", std::regex::ECMAScript | std::regex::icase), std::wregex (L"\\s*(?:,\\s*(?:and\\s+|but\\s+|so\\s+)?|:\\s+|\\band\\s+|\\bbut\\s+|\\balso\\s+|\\bplus\\s+|\\bwhile\\s+|\\bso\\s+)(?=" + starts[1] + L")", std::regex::ECMAScript | std::regex::icase) };
    const auto& soft = softly[n];
    const auto text = plainer (message.trim());
    std::wstring w (text.trim().toWideCharPointer());
    w = std::regex_replace (w, hard, std::wstring (L"\n"));
    // ("kick a little louder clap a little quieter hats to the right": no commas at all)
    static const std::wregex run (L"\\b(louder|quieter|softer|brighter|darker|wider|up|down|left|right) (?=(?:the |my )?" + kindName + L" (?:(?:a (?:little|bit|lot)|much|way|slightly) )*(?:louder|quieter|softer|brighter|darker|wider|to the|up|down)\\b)", std::regex::ECMAScript | std::regex::icase);
    w = std::regex_replace (w, run, std::wstring (L"$1\n"));
    w = std::regex_replace (w, soft, std::wstring (L"\n"));
    int asked = 0;
    for (auto& l : StringArray::fromLines (String (w.c_str())))
    {
        auto x = l.trim().trimCharactersAtStart (",. ").trimCharactersAtEnd (",.!? ");
        if (x.isEmpty() || has (x.toLowerCase(), L"^(and|then|also|please|thanks?|thank you|ok(ay)?|first|next|finally|too|hey|hi|yo|so|nice|cool|great)$"))
            continue;
        // (said without a verb: "lead muted", "no open hat", "tempo 100")
        for (auto& [re, by] : std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> {
                 { L"^(?:the |my )?(" KIND L") (?:muted|off)$", L"mute the $1" }, { L"^no (" KIND L")(?: at all| please| for now| anymore)*$", L"mute the $1" },
                 { L"^(?:the |my )?(" KIND L") (?:shouldn'?t|should not|mustn'?t|must not|doesn'?t need to|does not need to|isn'?t supposed to) play(?: for now| yet| right now| at all)*$", L"mute the $1" },
                 { L"^(?:i (?:want|need) )?(?:the |my )?(" KIND L") only on (?:beats? )?(\\d.*)$", L"put the $1 on beats $2" }, { L"^(" KIND L") on (every|all|beats?|\\d)(.*)$", L"put the $1 on $2$3" },
                 { L"^(?:the )?(?:tempo|bpm|speed) (?:at |to |of |should be )?(\\d{2,3})(?: bpm)?$", L"set the tempo to $1" }, { L"^(?:turn )?(?:the )?swing off$|^(?:remove|get rid of|turn off|lose|no more) (?:the |all the )?swing$", L"no swing" },
                 { L"^(?:hold|keep) (?:the |my )?(" KIND L") notes (?:a (?:bit|little) )?longer$", L"make the $1 notes longer" },
                 { L"^(?:the |my )?(" KIND L") ((?:notes )?(?:(?:a (?:little|bit|lot|touch)(?: bit)?|much|way|slightly) )*(?:louder|quieter|softer|brighter|darker|wider|shorter|longer|tighter|punchier)(?: and .*)?)$", L"make the $1 $2" } })
            x = replacedAnyCase (x, re, by);
        const auto low = x.toLowerCase();
        // "leave the kick alone", "but keep the hats where they are"
        if (const auto m = match (low, L"^(?:and |but |please |just )*(?:(?:leave|keep) (.+?) (?:alone|as (?:it|they) (?:is|are|was|were)|as is|the same|the way (?:it|they) (?:is|are)|(?:exactly )?(?:where|how|like) (?:it|they) (?:is|are|was|were)|untouched|unchanged)|(?:don'?t|do not|dont|without) (?:touch|touching|change|changing|mess with) (.+))$"); ! m.isEmpty())
        {
            out.alone << " " << (m[1].isNotEmpty() ? m[1] : m[2]);
            continue;
        }
        const std::wstring part (x.toWideCharPointer());
        const bool request = std::regex_search (part, begins)
            // ("I need to hear if the melody works": what for, not what)
            && ! has (low, L"^(and |so |because )?(i|we) (just )?(need|want|would like|wanna)( to)? (check|hear|know|see|think|understand|learn|focus|listen|work|be able|practi[cs]e|send|show)\\b|^(keep|leave) (the|its|that|this) (channel|sound|rest)$");
        if (has (low, L"^(keep|leave) (the|its|that|this) (channel|sound|rest)$")
            // (what is fine as it is)
            || has (low, L"^(?:\\w+ )?(?:the|my|that|this) \\w+(?: \\w+)? (?:is|are|sounds?|feels?|works?) (?:\\w+ )?(?:great|good|fine|perfect|nice|cool|amazing|ok|okay|awesome|dope|fire|sick|solid|right)(?: already| now| though)?$"))
            continue;
        if (! request && ! out.list.empty() && words (x) <= 5 && ! has (low, L"\\b(because|since|so that|when|while|which|that|if|is|are|i|we|he|she|they)\\b"))
        {
            out.list.back().text << ", " << x; // (more of the same: "mute the kick, the snare")
            continue;
        }
        const bool plainly = request && std::regex_search (part, startsVerb);
        asked += plainly ? 1 : 0;
        out.list.push_back ({ x, request });
    }
    const auto drop = [&out] { out.list.clear(); return out; };
    // (complaints about two things and nothing asked: "the clap is too loud and the pad is muddy")
    const bool complaints = statements && asked == 0 && std::count_if (out.list.begin(), out.list.end(), [&S] (auto& r) { return r.asked && ! targetsIn (r.text.toLowerCase(), S).list.empty(); }) > 1;
    if (complaints != statements || (asked == 0 && ! complaints))
        return drop();
    if (message.trim().endsWithChar ('?') && ! has (message.toLowerCase(), L"\\b(can|could|would|will) (you|u|ya|we)\\b"))
        return drop();
    // --- "it", "its" and "them" are what the one before was about; and what was wrong is only the reason for what is asked
    // ("the bass is too loud, turn it down")
    String who, both;
    bool pointed = false;
    int talkedOf = -1; // which one it was
    std::vector<int> reasons;
    const auto isReason = [&] (int i) { return i >= 0 && ! std::regex_search (std::wstring (out.list[static_cast<size_t> (i)].text.toWideCharPointer()), startsVerb); };
    for (int i = 0; i < static_cast<int> (out.list.size()); ++i)
    {
        auto& r = out.list[static_cast<size_t> (i)];
        const auto low = r.text.toLowerCase();
        r.text = replacedAnyCase (r.text, L"^((?:\\w+ )*?)(?:put|set|have|bring|get|turn|make) (the \\w+(?: hat)?)(?: down| up)? (?:at|to) (\\d+)%$", L"$1set the volume of $2 to $3%");
        if (const auto speed = match (low, L"\\b(?:set|put|bring|make|get) (?:it|the song|the beat|everything) (?:at|to) (\\d{2,3})(?: ?bpm)?$"); ! speed.isEmpty() && (who.isEmpty() || i == 0 || has (out.list[static_cast<size_t> (i - 1)].text.toLowerCase(), L"\\b(slow|fast|speed|tempo)\\b")))
        {
            r.text = "set the tempo to " + speed[1];
        }
        if (i > 0 && isReason (i - 1) && has (out.list[static_cast<size_t> (i - 1)].text.toLowerCase(), L"\\b(slow|fast|sluggish|drags|dragging|rushed)\\b") && has (r.text.toLowerCase(), L"\\b(speed|slow|tempo|faster|slower|bpm)\\b"))
        {
            reasons.push_back (i - 1);
            continue;
        }
        // (new sounds: from here on "it" is what was added)
        if (has (low, L"^(?:and |then |also |please |can you |could you )*(?:add|insert|put in|throw in|bring in|load|get me|give me|i want|i need|i'?d like) (?:\\d+|an?|some|another|more|new|several)\\b") && ! has (low, L"\\b(to|on|in|for|with) (the|it|them|my)\\b|\\b(reverb|delay|echo|drive|distortion|width|swing)\\b"))
        {
            who = {};
            continue;
        }
        if (both.isNotEmpty() && has (low, L"\\bboth\\b") && targetsIn (low, S).list.empty()) // ("pan the closed hat left and the open hat right, then turn both of them down")
        {
            r.text = replacedAnyCase (r.text, L"\\b(?:both(?: of (?:them|those|these))?|them both)\\b", both.toWideCharPointer());
            continue;
        }
        const bool exchange = has (low, L"\\b(swap|change|replace|trade) (it|its|them|that)\\b"); // ("swap it for finger snaps" is about the clap)
        if (const auto tg = targetsIn (low, S); ! exchange && tg.any() && ! tg.all && ! tg.master && (tg.drums || ! tg.list.empty()))
        {
            const auto wasWho = who;
            who = tg.names();
            if (! who.startsWith ("the "))
                who = "the " + who;
            if (wasWho.isNotEmpty() && wasWho != who)
                both = wasWho + " and " + who;
            talkedOf = i;
            continue;
        }
        if (const auto fx = match (low, L"^(?:and |then |also |please )*(?:add|give it|put|use) (?:(?:some|a bit of|a little|a touch of|more|a lot of|lots of) )*(reverb|delay|echo|drive|distortion|width)$"); ! fx.isEmpty() && who.isNotEmpty())
        {
            r.text << " on " << who;
            continue;
        }
        if (has (low, L"\\b(add|insert|another|new|with|song|beat|pattern|track|everything|melody|chords)\\b"))
        {
            if (has (low, L"\\b(add|insert|put|throw|stick|bring in|load|get me|give me)\\b"))
                who = {}; // (from here on it is what was added)
            continue;
        }
        if (who.isEmpty() || has (low, L"\\b(slow|speed|arrange|loop|play|export|render|save|faster|slower|tempo|bpm|undo|stop|start)\\b"))
            continue;
        const auto before = r.text;
        r.text = replacedAnyCase (r.text, L"\\bchange (?:its|their) sound to\\b", ("change " + who + " to").toWideCharPointer());
        r.text = replacedAnyCase (r.text, L"\\bchange (?:its|their) sound\\b", ("change the sound of " + who).toWideCharPointer());
        r.text = replacedAnyCase (r.text, L"\\b(?:its|their)\\b", (who + "'s").toWideCharPointer());
        r.text = replacedAnyCase (r.text, L"\\b(?:it|them|that one)\\b", who.toWideCharPointer());
        if (r.text != before && r.asked)
        {
            // (only when both are about the same: "the clap needs reverb but turn it down" is two wishes)
            const auto same = [&] (const wchar_t* re) { return has (out.list[static_cast<size_t> (i - 1)].text.toLowerCase(), re) && has (low, re); };
            const bool other = has (low, L"\\b(change|swap|replace)\\b");
            pointed = pointed || has (low, L"\\bswap\\b");
            if (talkedOf == i - 1 && isReason (talkedOf) && (other || has (out.list[static_cast<size_t> (i - 1)].text.toLowerCase(), L"\\bsounds? like\\b") || same (L"\\b(loud|louder|quiet|quieter|volume|up|down|hear)\\b")))
                reasons.push_back (talkedOf);
        }
    }
    for (int k = static_cast<int> (reasons.size()); --k >= 0;)
        out.list.erase (out.list.begin() + reasons[static_cast<size_t> (k)]);
    // one request alone is for the whole sentence, unless it was made clear here
    const auto wanted = std::count_if (out.list.begin(), out.list.end(), [] (auto& r) { return r.asked; });
    if (wanted < 2 && ! pointed && (out.alone.isEmpty() || out.list.empty() || ! targetsIn (out.list.back().text.toLowerCase(), S).any()))
        return drop();
    return out;
}
} // namespace

Requests requestsIn (const String& message, const juce::var& S)
{
    auto r = split (message, S, false);
    return r.list.empty() ? split (message, S, true) : r;
}
} // namespace bb::assistant
