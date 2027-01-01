#include "assistant/HelperGraph.h"

#include "assistant/HelperEdits.h"
#include "assistant/HelperWords.h"
#include "graph/Beats.h"
#include "graph/Compose.h"
#include "model/JsValue.h"
#include "model/Lookup.h"

namespace bb::assistant
{
namespace
{
using juce::String;
bool has (const String& t, const wchar_t* re) { return words::has (t, re); }
String first (const String& t, const wchar_t* re, int group = 1)
{
    const auto m = words::match (t, re);
    return m.size() > group ? m[group] : String();
}

struct Look { bool front = false; juce::var shown; };
Look& look()
{
    static Look l; // (message thread only)
    return l;
}

String moodIn (const String& t)
{
    for (auto& m : graph::moods())
        if (std::regex_search (std::wstring (t.toWideCharPointer()), std::wregex (std::wstring (L"\\b(?:") + String (m.words).toWideCharPointer() + L")\\b")))
            return m.id;
    return {};
}
String replaced (const String& s, const wchar_t* re, const wchar_t* with) { return std::regex_replace (std::wstring (s.toWideCharPointer()), std::wregex (re, std::regex::icase), with).c_str(); }
// a style or an artist, not only a mood ("sad")
bool namesStyle (const String& words)
{
    juce::Random any (1);
    const auto i = beatIdea (words, any);
    return i.named && ! i.moodOnly;
}
int countIn (const String& w)
{
    static const juce::StringArray names { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve" };
    if (w == "a" || w == "an")
        return 1;
    const int i = names.indexOf (w);
    return i >= 0 ? i : w.getIntValue();
}

// one request about a sheet
class Talk
{
public:
    LocalReply beat (const String& words, const String& mood, bool keepMelody, bool another);
    Talk (const String& question, const juce::var& project, juce::Random& r)
        : q (question.trim()), t (q.toLowerCase()), tune (tuneOf (project)), rnd (r)
    {
        songIsEmpty = true;
        if (const auto* patterns = js::get (project, "patterns").getArray())
            for (auto& p : *patterns)
                if (const auto* cells = js::get (p, "data").getDynamicObject())
                    for (auto& c : cells->getProperties())
                        if (js::get (c.value, "notes").size() > 0)
                            songIsEmpty = false;
                        else if (const auto* st = js::get (c.value, "steps").getArray())
                            songIsEmpty = songIsEmpty && std::none_of (st->begin(), st->end(), [] (auto& v) { return js::toNumber (v) > 0; });
        const auto saved = js::isObject (look().shown) ? look().shown : js::get (project, "graph");
        exists = js::isObject (saved) && js::get (saved, "lines").size() > 0;
        if (exists)
            sheet = graph::Sheet::from (saved);
    }
    std::optional<LocalReply> reply();

private:
    LocalReply changed (const String& say, int line = -1)
    {
        auto a = sheet.toVar();
        js::set (a, "do", "graph");
        js::set (a, "play", true);
        String s = say;
        if (line >= 0)
            s << "\n\nLine " << (line + 1) << (at (line).name.isNotEmpty() ? " (" + at (line).name + ")" : String()) << " is now: " << at (line).y << (at (line).loud.isNotEmpty() ? "\nHow loud: " + at (line).loud : String());
        return { s, { a } };
    }
    graph::Line& at (int i) { return sheet.lines[static_cast<size_t> (i)]; }
    int size() const { return static_cast<int> (sheet.lines.size()); }
    graph::Score score() const { return { sheet, tune }; }
    String nameOf (int i) { return at (i).name.isNotEmpty() ? at (i).name : "line " + String (i + 1); }

    std::optional<int> numbered() const // "line 2", "y2", "the second line"
    {
        if (const auto n = first (t, L"\\b(?:lines?|equations?|curves?|y) ?#?(\\d{1,2})\\b"); n.isNotEmpty())
            return n.getIntValue() - 1;
        static const juce::StringArray order { "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth" };
        if (const auto n = first (t, L"\\b(first|second|third|fourth|fifth|sixth|seventh|eighth|last) (?:line|equation|curve|one)\\b"); n.isNotEmpty())
            return n == "last" ? size() - 1 : order.indexOf (n);
        return {};
    }
    std::vector<int> named();   // the lines a request names
    int tuneLine();             // the melody; -1: there is none
    String asked;               // a part that was named but isn't there
    std::optional<LocalReply> written();  // an equation typed by hand
    std::optional<LocalReply> explained();
    std::optional<LocalReply> added (const String& mood);
    std::optional<LocalReply> edited (const String& mood);
    LocalReply composed (graph::Part part, const String& mood, bool fresh, int instead);
    std::optional<LocalReply> beats (const String& mood, bool plain);
    std::optional<LocalReply> whole (bool plain); // cleared, renamed, another tempo

    String q, t;
    graph::Tune tune;
    juce::Random& rnd;
    graph::Sheet sheet;
    bool exists = false, songIsEmpty = false;
};

int Talk::tuneLine()
{
    for (int i = 0; i < size(); ++i)
        if (at (i).name.containsIgnoreCase ("melody") || at (i).name.containsIgnoreCase ("tune"))
            return i;
    const auto s = score();
    for (int i = 0; i < size(); ++i)
        if (at (i).sound != graph::Sound::wave && ! at (i).name.containsIgnoreCase ("riser") && s.problem (i).isEmpty() && ! graph::isDrum (s, i) && graph::partOf (s, i) == graph::Part::melody)
            return i;
    return -1;
}

std::vector<int> Talk::named()
{
    if (const auto n = numbered())
    {
        if (*n >= 0 && *n < size())
            return { *n };
        asked = "line " + String (*n + 1);
        return {};
    }
    std::vector<int> out;
    for (int i = 0; i < size(); ++i)
    {
        auto n = at (i).name.toLowerCase().trim();
        if (n.length() < 3)
            continue;
        const auto one = n.endsWithChar ('s') ? n.dropLastCharacters (1) : n;
        if ((" " + t.retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789 -") + " ").contains (" " + n + " ") || t.containsWholeWord (one) || t.containsWholeWord (one + "s"))
            out.push_back (i);
    }
    // (all of the chord, not only its lowest note)
    if (out.size() == 1 && at (out[0]).name.equalsIgnoreCase ("chord"))
        for (int i = out[0] + 1; i < size() && at (i).name.startsWithIgnoreCase ("its "); ++i)
            out.push_back (i);
    if (! out.empty())
        return out;
    struct Role { const wchar_t* words; const char* names; };
    static const Role roles[] { { L"\\b(?:melod(?:y|ies)|tune|lead|hook|riff|top line)\\b", "melody" }, { L"\\b(?:kicks?|bass ?drums?)\\b", "kick" }, { L"\\b(?:hi.?)?hats?\\b", "hat" },
                                { L"\\b(?:claps?|snares?)\\b", "clap|snare" }, { L"\\b(?:bass ?lines?|bass|808s?)\\b", "bass|808|ground" }, { L"\\bchords?\\b", "chord|its third|its fifth|its seventh|stab" },
                                { L"\\barp(?:eggios?|s)?\\b", "arp" }, { L"\\bdrums?\\b", "kick|clap|snare|hat" } };
    for (auto& r : roles)
        if (has (t, r.words))
        {
            const auto names = juce::StringArray::fromTokens (r.names, "|", "");
            for (int i = 0; i < size(); ++i)
                for (auto& n : names)
                    if (at (i).name.containsIgnoreCase (n))
                    {
                        out.push_back (i);
                        break;
                    }
            if (out.empty() && names[0] == "melody")
                if (const int m = tuneLine(); m >= 0)
                    out.push_back (m);
            if (! out.empty())
                return out;
            asked = first (t, r.words, 0);
        }
    return out;
}

LocalReply Talk::composed (graph::Part part, const String& mood, bool fresh, int instead)
{
    static const char* const names[] { "melody", "arpeggio", "bass line", "chords", "wave" };
    const auto what = String (names[static_cast<int> (part)]);
    const auto kind = (mood.isNotEmpty() ? mood + " " : String()) + what;
    if (fresh)
    {
        sheet = {};
        sheet.title = kind.substring (0, 1).toUpperCase() + kind.substring (1);
    }
    // (a new one in place of the old one is written as if the old one weren't there)
    auto lines = graph::compose ({ part, mood }, sheet, tune, rnd);
    if (size() - (instead >= 0) + static_cast<int> (lines.size()) > static_cast<int> (graph::mostLines))
        return { "The graph is full: 12 lines is the most. Remove one first, like \"remove line 3\".", {} };
    int where = size();
    const auto before = instead >= 0 ? nameOf (instead) : String();
    if (instead >= 0 && lines.size() == 1)
    {
        const auto old = at (instead);
        if (old.name.isNotEmpty() && ! old.name.equalsIgnoreCase (what) && moodIn (old.name.toLowerCase()).isEmpty())
            lines[0].name = old.name; // ("Cowbell" stays; "Sad melody" isn't one any more)
        if (size() == 1)
            sheet.title = lines[0].name;
        lines[0].volume = old.volume;
        at (instead) = lines[0];
        where = instead;
    }
    else
        sheet.lines.insert (sheet.lines.end(), lines.begin(), lines.end());
    const auto one = (part == graph::Part::chords ? String() : String ("aeio").containsChar (kind[0]) ? String ("an ") : String ("a ")) + kind;
    return changed ((fresh ? "Here is " : instead >= 0 ? "I rewrote " + before + " as " : String ("I added ")) + one + ". " + graph::describe (score(), where)
                        + " Ask for another one, or for a change like \"higher\", \"faster\" or \"sadder\".", where);
}

// which of the graph's sounds is closest to the ones a style uses
graph::Sound soundOf (const juce::StringArray& ids, graph::Sound otherwise)
{
    using graph::Sound;
    static const std::pair<const wchar_t*, Sound> kinds[] {
        { L"cowbell", Sound::cowbell }, { L"bell|vib|kalimba|marimba|music.?box|glock|celesta|pluck", Sound::bell }, { L"organ|stab|accordion|brass|harmon", Sound::organ },
        { L"pulse|chip|square|warble|game", Sound::square }, { L"super|saw|scream|hard|reese|acid|buzz|distort|crunch|synth|violin|string|fuzz|lead", Sound::saw },
        { L"808|sub|sine|whistle|flute", Sound::sine } };
    for (auto& id : ids)
        for (auto& [re, s] : kinds)
            if (std::regex_search (std::wstring (id.toWideCharPointer()), std::wregex (re)))
                return s;
    return otherwise;
}

graph::BeatPlan planFor (const BeatIdea& idea, const String& mood, const graph::Tune& tune, juce::Random& rnd)
{
    graph::BeatPlan p;
    const auto& s = idea.style;
    const auto kind = s.genre.isNotEmpty() ? s.genre.toLowerCase() : s.id.toLowerCase();
    const auto name = (idea.name + " " + s.kind + " " + s.id).toLowerCase();
    const auto feels = [&s] (const char* w) { return juce::StringArray::fromTokens (s.feel, " ", "").contains (w); };
    p.title = mood.isNotEmpty() && ! name.contains (mood) && moodIn (name) != mood ? mood.substring (0, 1).toUpperCase() + mood.substring (1) + " " + (idea.name.substring (0, 2) == idea.name.substring (0, 2).toUpperCase() ? idea.name : idea.name.substring (0, 1).toLowerCase() + idea.name.substring (1)) : idea.name;
    p.bpm = std::round (idea.bpm);
    p.drums = idea.drums;
    p.bass = idea.bass;
    p.chords = idea.chords;
    // the chords, as the song's key has them
    std::vector<int> steps;
    for (int i = 0; i < 12; ++i)
        if (tune.scale[static_cast<size_t> (i)])
            steps.push_back (i);
    if (! s.chords.empty() && steps.size() >= 5)
    {
        const auto& c = s.chords[static_cast<size_t> (rnd.nextInt (static_cast<int> (s.chords.size())))];
        for (const int d : c)
            p.roots.push_back (steps[static_cast<size_t> (std::max (0, d)) % steps.size()]);
    }
    // what the melody feels like, when that isn't said
    struct Way { const wchar_t* re; juce::StringArray moods; double hard; double arpeggio; };
    static const Way ways[] {
        { L"hardtekk|hard techno|hardstyle|gabber|hardcore", { "dark", "angry" }, .9, .3 }, { L"chiptune|8.?bit|16.?bit|game|nintendo|sega", { "gaming" }, .2, .4 }, { L"phonk|memphis", { "bouncy", "dark" }, .6, 0 },
        { L"drill", { "sad", "dark", "mysterious" }, .4, .2 }, { L"rage|jerk|hyperpop", { "gaming", "bouncy" }, .5, .5 }, { L"trap soul|cloud|plugg", { "dreamy", "calm" }, .25, .3 }, { L"trap", { "dark", "mysterious", "sad" }, .5, .2 },
        { L"lo-?fi|chill", { "calm", "dreamy", "jazzy" }, .1, 0 }, { L"r&b|soul|dilla", { "calm", "jazzy" }, .15, 0 }, { L"hip hop|boom bap", { "jazzy", "calm" }, .3, 0 }, { L"trance", { "epic", "dreamy" }, .4, .6 },
        { L"techno|electro", { "dark", "mysterious" }, .55, .5 }, { L"drum and bass|jungle|liquid", { "dreamy", "sad" }, .4, .2 }, { L"dubstep|grime|metal|rock|punk", { "angry", "dark", "epic" }, .7, 0 },
        { L"synthwave|synthpop", { "epic", "dreamy" }, .3, .6 }, { L"garage|2-step|house|disco|funk", { "bouncy", "happy", "" }, .25, .2 }, { L"jersey|footwork|reggaeton|afro|amapiano|pop", { "bouncy", "happy" }, .3, .1 },
        { L"jazz|bossa|samba|swing", { "jazzy" }, .1, 0 }, { L"reggae|dub|country|folk", { "calm", "happy" }, .15, 0 }, { L"ambient|cinematic|film|baroque|romantic|minimal", { "dreamy", "epic" }, .1, .5 } };
    const Way* way = nullptr;
    for (auto& w : ways)
        if (way == nullptr && (has (name, w.re) || has (kind, w.re)))
            way = &w;
    p.mood = mood.isNotEmpty() ? mood : way != nullptr ? way->moods[rnd.nextInt (way->moods.size())] : String();
    p.hard = way != nullptr ? way->hard : .3;
    if (mood == "angry")
        p.hard = std::max (.7, p.hard);
    p.arpeggio = way != nullptr && rnd.nextDouble() < way->arpeggio;
    const auto bass = s.soundsFor ("bass");
    p.deep = bass.joinIntoString (" ").contains ("808") || has (kind, L"trap|drill");
    p.glide = p.deep && feels ("glide");
    p.bassSound = p.deep ? graph::Sound::sine : has (name + " " + bass.joinIntoString (" "), L"upright|finger|fbass|mellow|round|smooth|rubber|slap|sine|sub|chip") ? graph::Sound::triangle : graph::Sound::saw;
    p.chordSound = soundOf (s.soundsFor ("chords"), graph::Sound::triangle);
    if (p.chordSound == graph::Sound::cowbell || p.chordSound == graph::Sound::sine || p.chordSound == graph::Sound::bell)
        p.chordSound = graph::Sound::organ;
    auto leads = s.soundsFor ("lead");
    if (leads.size() > 1) // (not always the first)
        leads.move (rnd.nextInt (leads.size()), 0);
    p.leadSound = soundOf (leads, graph::Sound::triangle);
    if (p.mood == "gaming")
        p.leadSound = graph::Sound::square;
    p.sevenths = feels ("sevenths");
    if (has (kind, L"cinematic"))
        p.bars = 4;
    return p;
}

LocalReply Talk::beat (const String& words, const String& mood, bool keepMelody, bool another)
{
    const auto was = exists ? sheet.title : String();
    auto idea = beatIdea (words, rnd, was);
    if (another && ! idea.named && was.isNotEmpty()) // ("another one": of the same kind)
        if (auto again = beatIdea (was, rnd); again.named)
            idea = again;
    if (idea.key)
    {
        tune.key = idea.key->first;
        if (const auto* steps = model::scaleSteps (idea.key->second))
        {
            tune.scale.fill (false);
            for (const int s : *steps)
                tune.scale[static_cast<size_t> (s % 12)] = true;
        }
    }
    auto plan = planFor (idea, mood, tune, rnd);
    if (! plan.title.endsWithIgnoreCase ("beat"))
        plan.title << " beat";
    std::vector<graph::Line> keep;
    if (keepMelody)
        if (const int i = tuneLine(); i >= 0 && ! has (at (i).y.toLowerCase(), L"\\by\\d"))
            keep.push_back (at (i));
    sheet = graph::beat (plan, tune, rnd, keep);
    auto r = changed (String());
    juce::StringArray parts;
    for (auto& l : sheet.lines)
        if (! l.name.startsWith ("Its "))
            parts.add (l.name == "808" ? l.name : l.name == "Chord" ? String ("chords") : l.name.toLowerCase());
    const auto last = parts[parts.size() - 1];
    parts.remove (parts.size() - 1);
    const auto title = has (plan.title, L"^[A-Z][a-z]") && ! plan.title.contains (" style") ? plan.title.substring (0, 1).toLowerCase() + plan.title.substring (1) : plan.title;
    String say = "Here is a **" + title + "** made of " + String (size()) + " equations: " + parts.joinIntoString (", ") + " and " + (keep.empty() ? last : "your " + last) + ".";
    if (! idea.named && ! another)
        say << " You didn't name a style, so I picked one. Name any style, artist or mood to get that instead.";
    if (idea.key)
        r.actions.insert (0, js::obj ({ { "do", "scale" }, { "key", model::noteNames()[static_cast<size_t> (idea.key->first)] }, { "scale", idea.key->second } }));
    // its tempo, when nothing else plays at another one
    if (idea.tempoSaid || songIsEmpty)
        r.actions.insert (0, js::obj ({ { "do", "tempo" }, { "bpm", plan.bpm } }));
    else if (std::abs (plan.bpm - tune.bpm) > 4)
        say << " It is meant for " << juce::roundToInt (plan.bpm) << " BPM and your song is at " << juce::roundToInt (tune.bpm) << ": the button at the top of the graph sets it.";
    say << "\n\nSay \"another one\" for a new take, or change it: \"make the melody sadder\", \"add trap drums\", \"turn it into house\", \"remove the chords\". **Add all to the beat** puts it in the piano roll.";
    r.say = say;
    return r;
}

// a whole beat, in any words: "can you cook up some drill using math", "another one", "turn it into house"
std::optional<LocalReply> Talk::beats (const String& mood, bool plain)
{
    // what is left without the words that say "with equations"
    auto words = replaced (t, L"\\b(?:(?:using|with|from|out of|in|on|into|as|by|via|through|for|inside) )?(?:(?:only|just|nothing but|pure|the|some|my|a|an) ){0,3}(?:math\\w*|equ?[ao]\\w*[tsc]i?ons?|formula\\w*|functions?|curves?|(?:musical |music )?graph(?:s|ing|ed)?(?: (?:maker|window|section|thing|tool))?|desmos|sine waves?)\\b(?: (?:only|alone))?", L" ");
    words = replaced (words, L"\\s+", L" ").trim();
    const bool make = has (words, L"\\b(?:make|mak|create|creat|build|write|generate|give (?:me|us)|gimme|do|compose|produce|play|show me|cook(?: up)?|come up with|craft|design|put together|whip up|throw together|drop|start|try|spit|i (?:want|need|would like|wanna hear)|i'd like|let'?s (?:make|hear|do|try|have|get)|can (?:i|we) (?:get|have|hear)|how about|what about|maybe|need|want|another|new|random|surprise)\\b");
    const bool whole = has (words, L"\\b(?:beats?|songs?|tracks?|loops?|grooves?|rhythms?|instrumentals?|bangers?|jams?|music|drop|type beat|full (?:thing|one)|vibe|bop|something|anything|whatever|surprise me)\\b");
    const bool part = has (words, L"\\b(?:melod\\w*|tunes?|leads?|hooks?|riffs?|arp\\w*|chords?|progressions?|pads?|bass ?lines?|808s?|harmon\\w*|kicks?|hats?|hi.?hats?|snares?|claps?|risers?|octaves?|vibrato)\\b") && ! has (words, L"\\b(?:with|and|plus|including|has|full) (?:\\w+ ){0,3}(?:melod\\w*|chords?|bass|808s?|leads?|kicks?|hats?|snares?|claps?|arp\\w*)\\b.*$");
    const bool drums = has (words, L"\\b(?:drums?|percussion|drum ?(?:beat|loop|pattern))\\b");
    const auto idea = [&] { juce::Random any (1); return beatIdea (words, any); };
    const bool dont = has (words, L"\\b(?:don'?t|do not|never)\\b|^(?:what|why|how|explain|describe|is|are|does|did|who|when)\\b(?! about)");
    if (dont && ! has (words, L"^how about\\b|^what about\\b"))
        return std::nullopt;
    // drums of a style under what there is
    if (drums && exists && has (words, L"\\b(?:add|put|include|with|give (?:it|this|the)|layer|throw|change|swap|replace|new|different|other)\\b") && ! has (words, L"\\b(?:louder|quieter|remove|mute)\\b"))
    {
        const auto plan = planFor (beatIdea (words, rnd, sheet.title), mood, tune, rnd);
        const bool swap = has (words, L"\\b(?:change|swap|replace|new|different|other)\\b");
        if (swap)
        {
            const auto now = score();
            for (int i = size(); i-- > 0;)
                if (now.problem (i).isEmpty() && graph::isDrum (now, i))
                    sheet.removeLine (i);
        }
        const auto lines = graph::drumLines (plan, std::min<size_t> (5, graph::mostLines - sheet.lines.size()), rnd);
        if (lines.empty())
            return LocalReply { "The graph is full: 12 lines is the most. Remove one first, like \"remove line 3\".", {} };
        juce::StringArray names;
        for (auto& l : lines)
        {
            names.add (l.name.toLowerCase());
            sheet.lines.push_back (l);
        }
        return changed ("I " + String (swap ? "changed the drums to " : "added ") + "**" + plan.title + "** drums: " + names.joinIntoString (", ") + ".");
    }
    // the same, in another style
    if (exists && has (words, L"\\b(?:turn|change|convert|switch|flip|transform|remix|make|redo|rework) (?:it|this|that|everything|all of it|(?:the|this|my) (?:beat|loop|song|track|whole thing|thing)|these|them)?\\b.*\\b(?:into|to|like|more|a|an|as|style|sound)\\b|\\bmake (?:it|this|that) \\w+")
        && ! part && ! has (words, L"\\b(?:higher|lower|faster|slower|louder|quieter|bars?|octaves?)\\b") && has (words, L"\\b(?:it|this|that|everything|the|my|these|them)\\b"))
        // ("make it epic" is a mood, "make it epic house" is a style)
        if (namesStyle (words) && (moodIn (words).isEmpty() || ! has (words, L"\\bmake (?:it|this|that) (?:sound |feel )?(?:(?:a )?(?:bit|little|lot|way|much) )?(?:more )?\\w+[.!?]*$")))
            return beat (words, {}, true, false);
    if (part && ! whole)
        return std::nullopt;
    const bool again = has (words, L"^(?:please |ok |okay |now |and |give me |make |do |try |i want |can you (?:make|do|give me) )*(?:another|a (?:new|different|second)|one more|new|different|again|next)\\b(?: (?:one|beat|version|take|try|time|loop|song|idea))*(?: please| pls)?[.!?]*$|\\b(?:another|different|new) (?:\\w+ ){0,2}(?:one|beat|take|version|loop)\\b");
    if (again && ! (exists && has (words, L"\\b(?:line|melody)\\b")))
        return beat (words, mood, false, true);
    // "the beat", "my beat": what there is
    if (exists && has (words, L"\\b(?:the|my|this|that|to (?:it|this)) (?:\\w+ )?(?:beat|song|track|loop|groove|music)\\b") && ! has (words, L"\\b(?:like|new|whole)\\b"))
        return std::nullopt;
    if (exists && has (words, L"\\b(?:add|put in|include)\\b") && ! whole)
        return std::nullopt;
    if ((make || words.isEmpty() || has (words, L"^(?:something|anything) (?:like|in the style of|similar to)\\b") || has (words, L"\\btype beat\\b|\\bbeat\\b.*\\bplease\\b|^(?:an? |some )?[\\w&'-]+(?: [\\w&'-]+){0,3} (?:beat|loop|groove|instrumental|song|track)s?[.!?]*$")) && whole)
        return beat (words, mood, false, false);
    // a style on its own: "make drill with equations", "drill but with math"
    if (plain && ! part && (make || juce::StringArray::fromTokens (words, " ", "").size() <= 4) && ! words.isEmpty() && namesStyle (words) && idea().named)
        return beat (words, mood, false, false);
    return std::nullopt;
}

// "line 2 = 12 + 7sin(pi x)", "add the equation pick(4x, 0, 3, 7)"
std::optional<LocalReply> Talk::written()
{
    const auto looksWritten = [] (const String& s) { return s.containsAnyOf ("0123456789xt") && (has (s, L"[+*/^(){}·⌊=<>]|^\\s*-?[\\d.]+\\s*$") || s.trim() == "x"); };
    const auto tidy = [] (String s)
    {
        s = s.trim().trimCharactersAtEnd (".!?").trim();
        for (auto* c : { "\"", "`", "'" })
            s = s.unquoted().trim().trimCharactersAtStart (c).trimCharactersAtEnd (c);
        const auto m = words::match (s, L"^y\\s*\\d*\\s*=\\s*(.+)$");
        return m.isEmpty() ? s : m[1];
    };
    const auto wrong = [] (const String& y, const String& why) { return LocalReply { "I can't read \"" + y + "\": " + why + ". Press Formulas in the Graph window (F4) for things you can write.", {} }; };
    if (const auto m = words::match (q, L"\\b(?:[Ll]ine|[Ee]quation|[Cc]urve|y) ?(\\d{1,2})\\b\\s*(?:to be|to|=|:|as|into|with)\\s*(.+)$"); ! m.isEmpty() && looksWritten (m[2]))
    {
        const int i = m[1].getIntValue() - 1;
        const auto y = tidy (m[2]);
        const graph::Formula f (y, std::max (0, i));
        if (f.problem().isNotEmpty())
            return has (y.toLowerCase(), L"\\b(?:an?|the|something|more|less|bit|octaves?|semitones?|percent)\\b|%") ? std::nullopt : std::optional (wrong (y, f.problem()));
        if (i < 0 || i >= size())
            return LocalReply { "There is no line " + String (i + 1) + " in the graph. Say \"add " + y + "\" for a new one.", {} };
        at (i).y = y;
        return changed ("Done. " + graph::describe (score(), i), i);
    }
    if (const auto m = words::match (q, L"\\b(?:[Aa]dd|[Dd]raw|[Pp]lot|[Pp]lay|[Uu]se|[Gg]raph|[Tt]ry)\\b\\s*(?:the |an? |this )?(?:new )?(?:line|equation|curve|formula|function)?\\s*:?\\s*(.+)$"); ! m.isEmpty() && looksWritten (m[1]))
    {
        const auto y = tidy (m[1]);
        const graph::Formula f (y, size());
        if (f.problem().isNotEmpty())
            return std::nullopt;
        if (size() >= static_cast<int> (graph::mostLines))
            return LocalReply { "The graph is full: 12 lines is the most.", {} };
        if (! exists)
            sheet.title = "My graph";
        const bool wave = has (y, L"\\bt\\b");
        sheet.lines.push_back ({ "", y, "", wave ? graph::Sound::wave : graph::Sound::triangle, .45, 0, false, true });
        return changed ("Added. " + graph::describe (score(), size() - 1), size() - 1);
    }
    return std::nullopt;
}

std::optional<LocalReply> Talk::explained()
{
    if (! has (t, L"^(?:so |ok |and )?(?:what(?:'s| is| are| does| do)?|how does|how do|why|explain|describe|tell me|break down|walk me|help me understand)\\b") || has (t, L"\\bwhat (?:else )?can (?:you|i)\\b|\\bhow do (?:i|you) (?:make|open|add|use|change)\\b"))
        return std::nullopt;
    if (! exists)
        return std::nullopt;
    const auto s = score();
    auto which = named();
    if (which.empty() && asked.isNotEmpty())
        return LocalReply { "There is no " + asked + " in the graph. It has " + String (size()) + (size() == 1 ? " line." : " lines."), {} };
    if (which.size() == 1)
        return LocalReply { "Line " + String (which[0] + 1) + (at (which[0]).name.isNotEmpty() ? " (" + at (which[0]).name + ")" : String()) + " is " + at (which[0]).y + "\n\n" + graph::describe (s, which[0]), {} };
    if (which.empty() && ! has (t, L"\\b(?:graph|equations?|formulas?|lines?|curves?|this|it|here)\\b"))
        return std::nullopt;
    String say = (sheet.title.isNotEmpty() ? "\"" + sheet.title + "\" is " : String ("This graph is ")) + String (sheet.bars) + (sheet.bars == 1 ? " bar" : " bars") + " long and has " + String (size()) + (size() == 1 ? " line:" : " lines:");
    for (int i = 0; i < size(); ++i)
        if (which.empty() || std::find (which.begin(), which.end(), i) != which.end())
            say << "\n\n" << (i + 1) << ". " << (at (i).name.isNotEmpty() ? at (i).name + ": " : String()) << graph::describe (s, i);
    return LocalReply { say, {} };
}

std::optional<LocalReply> Talk::added (const String& mood)
{
    const bool add = has (t, L"\\b(?:add|put|include|another|also|layer|throw in|with a)\\b");
    const bool make = has (t, L"\\b(?:make|create|write|compose|generate|give me|do|build|come up with|i (?:want|need)|new|show me)\\b");
    if (! add && ! make)
        return std::nullopt;
    if (numbered() && ! (add && has (t, L"\\b(?:harmon|octave|voice|counter)")))
        return std::nullopt; // ("make line 2 ...")
    // "make the melody sadder" is a change
    const bool the = has (t, L"\\b(?:the|my|this|that|its) (?:\\w+ ){0,1}(?:melody|tune|lead|arpeggio|arp|bass ?line|bass|chords?|kicks?|hats?|claps?|snares?|riser|drums)\\b") && ! add && ! has (t, L"\\bnew\\b");
    if (the && exists)
        return std::nullopt;
    // an octave above, a harmony
    if (exists && has (t, L"\\b(?:harmony|harmonies|second voice|octave (?:up|above|higher|down|below|lower)|counter ?melody|double)\\b") && add && ! has (t, L"\\bas fast\\b"))
    {
        const auto which = named();
        const int from = which.empty() ? tuneLine() : which[0];
        if (from < 0)
            return LocalReply { "There is no melody in the graph yet. Say \"add a melody\".", {} };
        if (size() >= static_cast<int> (graph::mostLines))
            return LocalReply { "The graph is full: 12 lines is the most.", {} };
        const bool octave = has (t, L"\\boctave|\\bdouble\\b"), below = has (t, L"\\b(?:down|below|lower|under)\\b"), counter = has (t, L"\\bcounter");
        auto l = at (from);
        const auto source = "y" + String (from + 1);
        l.name = octave ? "Octave" : counter ? "Counter melody" : "Harmony";
        l.y = counter ? "24 - " + source + " / 2 {euclid(3, 8, 2x)}" : source + (octave ? (below ? " - 12" : " + 12") : (below ? " - 5" : " + 4"));
        l.volume *= .6;
        l.inKey = l.inKey || ! octave;
        sheet.lines.push_back (l);
        return changed ("I added a line that follows " + nameOf (from) + (octave ? (below ? ", an octave lower" : ", an octave higher") : counter ? ": it goes down where that one goes up" : ", a third above and in key") + ". Change that line and this one changes with it.", size() - 1);
    }
    // drums and risers
    static const std::pair<const wchar_t*, const char*> drums[] { { L"\\bkicks?\\b", "Kick" }, { L"\\b(?:hi.?)?hats?\\b", "Hats" }, { L"\\bclaps?\\b", "Clap" }, { L"\\bsnares?\\b", "Snare" }, { L"\\b(?:riser|sweep|build.?up)\\b", "Riser" } };
    juce::StringArray put;
    if (! exists && add)
        sheet.title = "My graph";
    const bool allDrums = has (t, L"\\bdrums?\\b");
    if (add || (! has (t, L"\\b(?:melod|tune|arp|chord|bass)") && make))
        for (auto& [re, name] : drums)
            if ((has (t, re) || (allDrums && String (name) != "Riser" && String (name) != "Snare")) && size() < static_cast<int> (graph::mostLines))
            {
                for (auto& l : graph::starters())
                    if (l.name == (String (name) == "Snare" ? "Clap" : name))
                    {
                        sheet.lines.push_back (l);
                        if (String (name) == "Snare")
                        {
                            at (size() - 1).name = "Snare";
                            at (size() - 1).y = "8 {mod(x, 2) >= 1}";
                            at (size() - 1).loud = "e^(-7{x})";
                        }
                        else if (String (name) == "Riser" && sheet.bars != 2)
                            at (size() - 1).loud = "x/" + String (sheet.bars * 4);
                    }
                put.add (String (name).toLowerCase());
            }
    if (! put.isEmpty())
        return changed ("I added " + String (put.size() == 1 && ! put[0].endsWithChar ('s') ? "a " : "") + put.joinIntoString (" and ") + " to the graph.", put.size() == 1 ? size() - 1 : -1);

    const bool arp = has (t, L"\\barp(?:eggio|s|eggios)?\\b"), bass = has (t, L"\\b(?:bass(?: ?lines?)?|808s?)\\b"), chords = has (t, L"\\b(?:chords?|progression|pads?)\\b"),
               wave = has (t, L"\\b(?:wavy|waves?|siren|sine curve|flowing|sliding|curvy|swirl\\w*)\\b"), melody = has (t, L"\\b(?:melod(?:y|ies)|tune|lead|hook|riff|something|line|music|equations?|formulas?|one)\\b");
    if (! arp && ! bass && ! chords && ! wave && ! melody)
        return std::nullopt;
    const auto part = arp ? graph::Part::arpeggio : chords && ! melody ? graph::Part::chords : bass && ! has (t, L"\\bmelod") ? graph::Part::bass : wave ? graph::Part::wave : graph::Part::melody;
    // a new melody takes the old one's place, over the same beat; "add" puts one more in
    if (add || ! exists || part != graph::Part::melody)
        return composed (part, mood, ! exists, -1);
    return composed (part, mood, false, tuneLine());
}

std::optional<LocalReply> Talk::edited (const String& mood)
{
    if (! exists)
        return std::nullopt;
    auto which = named();
    if (which.empty() && asked.isNotEmpty())
        return LocalReply { asked.startsWith ("line ") ? "There is no " + asked + " in the graph. It has " + String (size()) + (size() == 1 ? " line." : " lines.") : "There is no " + asked + " in the graph. Say \"add a " + asked.trimCharactersAtEnd ("s") + "\" to get one.", {} };
    const bool everything = which.empty();
    const bool named_ = ! everything;
    // the length
    if (const auto m = words::match (t, L"\\b(1|2|4|one|two|four)[ -]bars?\\b"); ! m.isEmpty() && has (t, L"\\b(?:make|set|change|long|length|loop)\\b"))
    {
        sheet.bars = countIn (m[1]);
        return changed ("The graph is " + String (sheet.bars) + (sheet.bars == 1 ? " bar" : " bars") + " long now.");
    }
    if (has (t, L"\\b(?:remove|delete|get rid of|take (?:out|away)|drop the|lose the)\\b"))
    {
        if (everything)
            return std::nullopt;
        juce::StringArray gone;
        for (size_t i = which.size(); i-- > 0;)
        {
            gone.insert (0, nameOf (which[i]));
            sheet.removeLine (which[i]);
        }
        if (sheet.lines.empty())
            return LocalReply { "That is the only line. Say \"make a new melody\" to replace it.", {} };
        return changed ("I removed " + gone.joinIntoString (" and ") + ".");
    }
    if (has (t, L"\\b(?:unmute|turn (?:\\w+ ){0,3}on|bring back)\\b") && named_)
    {
        for (const int i : which)
            at (i).on = true;
        return changed (nameOf (which[0]) + " is on again.");
    }
    if (has (t, L"\\b(?:mute|silence|turn (?:\\w+ ){0,3}off|switch off)\\b") && named_)
    {
        for (const int i : which)
            at (i).on = false;
        return changed (nameOf (which[0]) + " is off. Say \"turn it on\" with its name to hear it again.");
    }
    if (has (t, L"\\b(?:solo|only (?:play|hear)|just (?:play|the))\\b") && named_)
    {
        for (int i = 0; i < size(); ++i)
            at (i).on = std::find (which.begin(), which.end(), i) != which.end();
        return changed ("Only " + nameOf (which[0]) + " is on now.");
    }

    // what can be said about how it sounds; without a name the notes are the melody's, and the loudness everyone's
    const int tuneAt = tuneLine();
    const auto forNotes = everything ? (tuneAt >= 0 ? std::vector<int> { tuneAt } : std::vector<int> { 0 }) : which;
    const auto names = [&] (const std::vector<int>& v) { juce::StringArray n; for (const int i : v) n.add (nameOf (i)); return n.joinIntoString (" and "); };
    juce::StringArray did;
    int touched = -1;
    const auto each = [&] (const std::vector<int>& v, const std::function<void (graph::Line&)>& f) { for (const int i : v) f (at (i)); touched = v.size() == 1 ? v[0] : touched; };
    std::vector<int> all;
    for (int i = 0; i < size(); ++i)
        all.push_back (i);

    // louder, quieter
    if (const auto p = first (t, L"\\b(?:volume|loud\\w*|to)\\b[^%]*?(\\d{1,3}) ?(?:%|percent)"); p.isNotEmpty())
    {
        each (everything ? all : which, [&] (auto& l) { l.volume = std::clamp (p.getIntValue() / 100.0, 0.0, 1.0); });
        did.add ("the volume of " + (everything ? String ("every line") : names (which)) + " is " + p + "% now");
    }
    else if (const bool up = has (t, L"\\b(?:louder|turn (?:\\w+ ){0,3}up|more volume|too quiet|can't hear)\\b"); up || has (t, L"\\b(?:quieter|softer|turn (?:\\w+ ){0,3}down|less volume|too loud)\\b"))
    {
        each (everything ? all : which, [&] (auto& l) { l.volume = std::clamp (l.volume * (up ? 1.4 : .7), .03, 1.0); });
        did.add ((everything ? String ("everything") : names (which)) + " is " + (up ? "louder" : "quieter"));
    }
    // over and over, from the start: a riser at the end of the loop
    if (has (t, L"\\b(?:repeat\\w*|over and over|loop(?:s|ing)?|keeps? (?:going|playing|coming)|again and again|back to back|start(?:s|ing)? over)\\b"))
    {
        std::vector<int> ones = which;
        if (everything)
            for (int i = 0; i < size(); ++i)
                if (auto l = at (i); graph::repeat (l, sheet.beats()))
                    ones.push_back (i);
        juce::StringArray now;
        for (const int i : ones)
            if (graph::repeat (at (i), sheet.beats()))
            {
                now.add (nameOf (i));
                touched = i;
            }
        if (! now.isEmpty())
            did.add (now.joinIntoString (" and ") + " starts over as soon as it ends, with one line");
        else if (named_)
            return LocalReply { nameOf (which[0]) + " fills the graph already, and the graph itself plays over and over. To make it start over more often, use mod(x, 2) in place of x: it goes back to 0 every 2 beats.", {} };
    }
    // another sound
    const auto kinds = graph::sounds();
    for (size_t i = 0; i < kinds.size(); ++i)
        if (has (t, L"\\b(?:to|into|a|an|use|with|sound|as|like) (?:\\w+ ){0,2}\\w") && has (t, (std::wstring (L"\\b") + (String (kinds[i].id) == "wave" ? String ("raw wave") : String (kinds[i].id) == "sine" ? String ("(?:sine|pure tone)") : String (kinds[i].id)).toWideCharPointer() + L"(?:tooth)?(?: waves?)?\\b").c_str()) && ! at (forNotes[0]).name.equalsIgnoreCase (kinds[i].name))
        {
            each (forNotes, [&] (auto& l) { l.sound = static_cast<graph::Sound> (i); });
            did.add (names (forNotes) + " plays with the " + String (kinds[i].name).toLowerCase() + " sound");
            break;
        }
    // higher, lower
    if (const bool up = has (t, L"\\b(?:higher|up an? octave|octaves? (?:up|higher)|(?:up|raise|raised|transpose) (?:it )?(?:by )?\\w+ (?:octaves?|semitones?|steps?|notes?)|pitch (?:it )?up|too low)\\b"),
        down = has (t, L"\\b(?:lower|deeper|down an? octave|octaves? (?:down|lower)|down (?:by )?\\w+ (?:octaves?|semitones?|steps?|notes?)|pitch (?:it )?down|too high)\\b"); up || down)
    {
        const auto m = words::match (t, L"\\b(\\d+|an?|one|two|three|four|five|six|seven|eight|nine|ten) (octaves?|semitones?|half.?steps?|steps?|notes?)\\b");
        const double by = (m.isEmpty() ? 12 : countIn (m[1]) * (m[2].startsWith ("octave") ? 12 : 1)) * (down ? -1 : 1);
        bool worked = false;
        each (forNotes, [&] (auto& l) { if (const auto y = graph::moved (l.y, by)) { l.y = *y; worked = true; } });
        if (worked)
        {
            const int n = static_cast<int> (std::abs (by));
            did.add (names (forNotes) + " is " + (n % 12 == 0 ? (n == 12 ? String ("an octave") : String (n / 12) + " octaves") : String (n) + (n == 1 ? " semitone" : " semitones")) + (up ? " higher" : " lower"));
        }
    }
    // faster, slower
    if (const bool fast = has (t, L"\\b(?:faster|twice as fast|double (?:the )?(?:speed|time)|double.?time|speed (?:it )?up|quicker|more notes|busier)\\b"); fast || has (t, L"\\b(?:slower|half (?:the )?(?:speed|time)|half.?time|slow (?:it )?down|half as fast)\\b"))
    {
        each (forNotes, [&] (auto& l) { l.y = graph::faster (l.y, fast ? 2 : .5); l.loud = graph::faster (l.loud, fast ? 2 : .5); });
        did.add (names (forNotes) + (fast ? " is twice as fast" : " is half as fast"));
    }
    else if (has (t, L"\\b(?:fewer notes|less busy|simpler|simplify|sparser|too busy|more space)\\b"))
    {
        each (forNotes, [&] (auto& l) { l.y = graph::limited (l.y, l.y.contains ("4x") ? "{euclid(5, 16, 4x)}" : "{euclid(3, 8, 2x)}"); });
        did.add (names (forNotes) + " has fewer notes");
    }
    // short or long notes
    if (const bool brief = has (t, L"\\b(?:shorter|pluck(?:y|ier)|staccato|tighter|snappier|choppy)\\b"); brief || has (t, L"\\b(?:longer notes|sustain(?:ed)?|legato|held|hold (?:the|it)|ring out|longer)\\b"))
    {
        each (forNotes, [&] (auto& l)
        {
            const auto rate = first (l.y, L"pick\\(([\\d.]*x)(?:/|,)");
            l.loud = (brief ? "e^(-4{" : "1 - 0.2{") + (rate.isNotEmpty() ? rate : String ("2x")) + (brief ? "})" : "}");
        });
        did.add ("the notes of " + names (forNotes) + (brief ? " are shorter" : " ring longer"));
    }
    if (has (t, L"\\b(?:vibrato|wobbl\\w+|tremble|shak(?:e|y))\\b") && ! has (t, L"\\b(?:no|less|remove|without)\\b"))
    {
        each (forNotes, [] (auto& l) { l.y = l.y.trim() + String (juce::CharPointer_UTF8 (" + 0.4sin(12πx)")); l.inKey = false; });
        did.add (names (forNotes) + " has a vibrato");
    }
    if (const bool less = has (t, L"\\b(?:cleaner|less (?:grit|dirt|distort\\w*)|no (?:grit|distortion)|remove the (?:grit|distortion))\\b"); less || has (t, L"\\b(?:grit(?:ty|tier)?|distort\\w*|dirt(?:y|ier)|crunch\\w*|harder|heavier|fatter|punchier)\\b"))
    {
        each (forNotes, [&] (auto& l) { l.grit = less ? 0 : std::min (1.0, l.grit + .3); });
        did.add (names (forNotes) + (less ? " is clean" : " has more grit"));
    }
    if (has (t, L"\\b(?:in key|in tune|snap to|fits? the key|right notes|sounds? (?:off|wrong)|out of (?:key|tune))\\b"))
    {
        each (forNotes, [] (auto& l) { l.inKey = true; });
        did.add (names (forNotes) + " stays in your song's key");
    }
    if (! did.isEmpty())
    {
        String s = did.joinIntoString (", ");
        return changed (s.substring (0, 1).toUpperCase() + s.substring (1) + ".", touched);
    }
    // another mood or another melody: written again
    const bool again = has (t, L"\\b(?:different|another|new|change|surprise|random(?:ize|ise)?|rewrite|redo|variation|again|better|more interesting|something else|boring)\\b");
    if (mood.isNotEmpty() || (again && (named_ || has (t, L"\\b(?:it|this|that|one|graph|equations?|notes?)\\b"))))
    {
        const int i = forNotes[0];
        if (i < 0 || i >= size() || graph::isDrum (score(), i))
            return std::nullopt;
        const auto name = at (i).name.toLowerCase();
        const bool lead = i == tuneAt;
        const auto part = name.contains ("arp") ? graph::Part::arpeggio : name.contains ("wave") ? graph::Part::wave : ! lead && graph::partOf (score(), i) == graph::Part::bass ? graph::Part::bass : graph::Part::melody;
        String was = mood;
        if (was.isEmpty()) // ("another one": of the same kind)
            was = moodIn (name + " " + sheet.title.toLowerCase());
        return composed (part, was, false, i);
    }
    return std::nullopt;
}

// the graph as a whole
std::optional<LocalReply> Talk::whole (bool plain)
{
    if (has (t, L"\\b(?:clear|empty|wipe|erase|reset|start (?:over|fresh|again|from scratch|clean)|(?:delete|remove|get rid of) (?:all|every\\w*)|blank)\\b") && ! numbered()
        && (has (t, L"\\b(?:graph|equations?|lines?|everything|all|it|over|fresh|scratch|formulas?|curves?)\\b") || ! plain) && ! has (t, L"\\b(?:make|write|create|give me)\\b"))
    {
        if (! exists)
            return LocalReply { "The graph is empty already. Say \"make a drill beat\" or \"make a sad melody\" to start one.", {} };
        return LocalReply { "The graph is empty now. Undo (Ctrl+Z) brings the equations back.", { js::obj ({ { "do", "graph" }, { "clear", true } }) } };
    }
    if (const auto m = words::match (q, L"\\b(?:[Rr]ename|[Cc]all|[Nn]ame|[Tt]itle) (?:it|this|the graph|this graph|the title|my graph)(?: to| as)? [\"']?(.+?)[\"']?[.!]*$"); ! m.isEmpty() && exists)
    {
        sheet.title = m[1].trim().substring (0, 60);
        auto r = changed ("The graph is called \"" + sheet.title + "\" now.");
        js::set (r.actions.getReference (0), "play", false);
        return r;
    }
    // "make the beat faster": all of it, so the tempo
    if (exists && ! numbered() && has (t, L"\\b(?:the|this|my) (?:whole |entire )?(?:beat|loop|song|track|thing|graph|everything)\\b|\\beverything\\b"))
        if (const bool fast = has (t, L"\\b(?:faster|speed (?:it )?up|quicker)\\b"); fast || has (t, L"\\b(?:slower|slow (?:it )?down)\\b"))
        {
            const double bpm = std::round (std::clamp (tune.bpm * (fast ? 1.12 : .88), 40.0, 240.0));
            return LocalReply { "The whole beat is " + String (fast ? "faster" : "slower") + ": your song is at " + String (juce::roundToInt (bpm)) + " BPM now. To change one line only, name it: \"make the melody twice as fast\".", { js::obj ({ { "do", "tempo" }, { "bpm", bpm } }) } };
        }
    return std::nullopt;
}

std::optional<LocalReply> Talk::reply()
{
    const bool math = has (t, L"\\b(?:math(?!.?(?:rock|metal|core|pop)\\b)|maths|math?e?matics|math?e?m?atical(?:ly)?|equ?[ao]\\w*[tsc]i?ons?|formula\\w*|desmos)\\b");
    const bool graph = has (t, L"\\bgraph(?:s|ing)?\\b") && ! has (t, L"\\b(?:pitch|eq|sidechain|volume|automation|velocity|curve) graph|\\bgraph of\\b");
    const bool line = exists && has (t, L"\\b(?:line|curve|y) ?#?\\d{1,2}\\b|\\b(?:first|second|third|fourth|fifth|sixth|last) (?:line|curve)\\b");
    const bool elsewhere = has (t, L"\\b(?:rack|piano roll|playlist|mixer|sampler|pattern|vocals?|browser|export|channels?|tutorial|undo|redo|plug.?ins?|arrange\\w*|arrangement|normal beat)\\b|\\b(?:set|change|what'?s?|is) (?:\\w+ ){0,3}(?:tempo|bpm)\\b");
    const bool front = look().front && ! elsewhere;
    const bool plain = math || graph || line; // (it says so itself)
    if (! plain && ! front)
        return std::nullopt;
    if (plain && (has (t, L"^(?:please |can you |could you )?(?:open|show|bring up|go to|switch to|launch|pull up|where(?:'s| is))\\b(?! me (?:a|an|some)\\b)") || has (t, L"^(?:the )?(?:musical |math |music )?graph(?: window| section| maker)?$")))
        return LocalReply { "Here is the Graph (F4): every line is an equation, and its curve is the sound. Ask me for any kind of beat or melody, or pick one of the Examples.", { js::obj ({ { "do", "open" }, { "window", "graph" } }) } };
    if (auto r = written())
        return r;
    const auto mood = moodIn (t);
    if (auto r = whole (plain))
        return r;
    if (! line)
        if (auto r = beats (mood, plain))
            return r;
    if (auto r = explained())
        return r;
    if (auto r = added (mood))
        return r;
    if (auto r = edited (mood))
        return r;
    if (! plain)
        return std::nullopt;
    // it is about the graph, and that is all that is clear
    if (has (t, L"\\b(?:make|change|add|write|create|can you|help|how)\\b"))
        return LocalReply { "In the Graph (F4) I can write equations for you and change the ones you have. Try:\n\n"
                            "- \"make a drill beat\", \"something like Travis Scott\", \"another one\", \"turn it into house\"\n"
                            "- \"make a sad melody\" (or happy, dark, dreamy, calm, epic, angry, mysterious, eastern, jazzy, bouncy, video game)\n"
                            "- \"add an arpeggio\", \"add a bass line\", \"add chords\", \"add a harmony\", \"add a kick\"\n"
                            "- \"make line 2 an octave higher\", \"the melody twice as fast\", \"change line 1 to a bell\", \"fewer notes\"\n"
                            "- \"what does line 1 do?\"\n"
                            "- \"line 1 = 12 + 7sin(pi x)\"",
                            { js::obj ({ { "do", "open" }, { "window", "graph" } }) } };
    return std::nullopt;
}
} // namespace

graph::Tune tuneOf (const juce::var& S)
{
    graph::Tune t;
    if (const double bpm = js::toNumber (js::get (S, "bpm")); std::isfinite (bpm))
        t.bpm = std::clamp (bpm, 40.0, 240.0);
    const auto k = songKey (S);
    t.key = k.root;
    if (const auto* steps = model::scaleSteps (k.scale))
    {
        t.scale.fill (false);
        for (const int s : *steps)
            t.scale[static_cast<size_t> (s % 12)] = true;
    }
    return t;
}

void lookingAt (bool graphInFront, const juce::var& shown) { look() = { graphInFront, shown }; }

LocalReply graphBeat (const juce::String& style, const juce::var& S, juce::Random& rnd) { return Talk (style, S, rnd).beat (style, moodIn (style.toLowerCase()), false, false); }
std::optional<LocalReply> graphWords (const juce::String& q, const juce::var& S, juce::Random& rnd) { return Talk (q, S, rnd).reply(); }
} // namespace bb::assistant
