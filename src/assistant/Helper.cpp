#include "assistant/Helper.h"
#include "model/PatternMix.h"

#include "assistant/Actions.h"
#include "assistant/HelperCommands.h"
#include "model/FreePlugins.h"
#include "model/ProjectState.h"
#include "assistant/HelperMeaning.h"
#include "assistant/HelperSeveral.h"
#include "assistant/HelperEdits.h"
#include "assistant/HelperStyles.h"
#include "assistant/HelperGraph.h"
#include "assistant/HelperVocals.h"
#include "assistant/MusicMap.h"
#include "assistant/HelperWords.h"
#include "assistant/Lesson.h"
#include "assistant/Prompt.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <BinaryData.h>

#include <map>
#include <optional>
#include <regex>
#include <utility>

namespace bb::assistant
{
namespace
{
using js::obj;

struct Nav
{
    std::wregex re;
    juce::var steps;
    juce::String say;
};
const std::vector<Nav>& nav()
{
    static const std::vector<Nav> list = []
    {
        std::vector<Nav> out;
        const auto& cat = model::SoundCatalog::builtIn();
        const auto v = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::assistantnav_json, BinaryData::assistantnav_jsonSize));
        for (auto& e : *v.getArray())
            out.push_back ({ std::wregex (std::wstring (js::get (e, "re").toString().toWideCharPointer()), std::regex::ECMAScript), js::get (e, "steps"),
                             js::get (e, "say").toString().replace ("{{SOUND_COUNT}}", juce::String (static_cast<int> (cat.all().size())))
                                 .replace ("{{CAT_COUNT}}", juce::String (static_cast<int> (cat.categories().size()))) });
        return out;
    }();
    return list;
}

bool has (const juce::String& t, const wchar_t* re)
{
    static std::map<std::wstring, std::wregex> cache; // (message thread only)
    auto it = cache.find (re);
    if (it == cache.end())
        it = cache.emplace (re, std::wregex (re, std::regex::ECMAScript)).first;
    return std::regex_search (std::wstring (t.toWideCharPointer()), it->second);
}

template <typename T>
const T& pick (const std::vector<T>& a, juce::Random& r)
{
    return a[static_cast<size_t> (r.nextInt (static_cast<int> (a.size())))];
}

// "in D minor", "f# major", "Bb min"
std::optional<std::pair<int, juce::String>> keyFrom (const juce::String& t)
{
    std::wsmatch m;
    const std::wstring w (t.toWideCharPointer());
    if (! std::regex_search (w, m, std::wregex (LR"(\b([a-g])\s*(#|sharp|b|flat)?\s*(major|minor|maj|min|m)\b)", std::regex::ECMAScript | std::regex::icase)))
        return std::nullopt;
    int k = *model::keyIndex (juce::String (m.str (1).c_str()).toUpperCase());
    const juce::String acc (m.str (2).c_str());
    if (acc == "#" || acc.equalsIgnoreCase ("sharp"))
        ++k;
    if (acc.equalsIgnoreCase ("b") || acc.equalsIgnoreCase ("flat"))
        --k;
    const juce::String q (m.str (3).c_str());
    return std::pair { (k + 12) % 12, q.startsWithIgnoreCase ("maj") ? juce::String ("major") : juce::String ("minor") };
}

std::vector<int> prog (const juce::String& scale, juce::Random& r)
{
    static const std::vector<std::vector<int>> major { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 3, 4, 0, 5 }, { 0, 3, 4, 3 }, { 5, 3, 0, 4 }, { 0, 2, 3, 4 }, { 3, 0, 4, 5 }, { 1, 4, 0, 5 }, { 0, 4, 1, 3 } };
    static const std::vector<std::vector<int>> minor { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 }, { 5, 6, 0, 2 }, { 0, 2, 5, 6 }, { 0, 3, 5, 4 }, { 5, 3, 0, 6 }, { 0, 6, 3, 5 } };
    return pick (scale == "major" ? major : minor, r);
}

juce::var note (int p, double s, double l, double v) { return juce::Array<juce::var> { p, s, l, v }; }

// ---------------------------------------------------------------------------
// writing music: beats, chords, bass lines, melodies, arpeggios, a whole loop, a song
struct Beat
{
    juce::String name, tag;
    double bpm = 120, swing = 0;
    std::vector<std::pair<juce::String, juce::String>> parts;
    juce::String bass {}, chords {}, lead {}; // the rhythms of the parts that play notes
};
struct Genre
{
    const wchar_t* re;
    juce::String tag; // one of the built-in grooves, by its tag; empty: the beat below
    Beat beat {};
};
const std::vector<Genre>& genres()
{
    static const std::vector<Genre> g {
        { L"\\bdrill\\b", {}, { "Drill slide", "drill", 142, 0, { { "kick", "x-----x---x-----" }, { "snare", "------x-----x---" }, { "hat", "x--x--x-x--x--x-" }, { "openhat", "--------------x-" } } } },
        { L"\\bphonk\\b", {}, { "Phonk drift", "phonk", 130, 0, { { "kick", "x--x--x---x-x---" }, { "clap", "----x-------x---" }, { "cowbell", "x-xx-x-xx-x-xx-x" }, { "hat", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\bjersey\\b", {}, { "Jersey club", "jersey club", 140, 0, { { "kick", "x---x---x--x--x-" }, { "clap", "----x-------x---" }, { "hat", "--x---x---x---x-" } } } },
        { L"\\b(uk ?g|garage|2.?step|two.?step)\\b", {}, { "Garage shuffle", "UK garage", 132, .3, { { "kick", "x---------x-----" }, { "clap", "----x-------x---" }, { "hat", "--x---x---x---x-" }, { "rim", "---x--x----x--x-" } } } },
        { L"\\bdub.?step\\b", {}, { "Half-time wobble", "dubstep", 140, 0, { { "kick", "x-----x---x-----" }, { "snare", "--------x-------" }, { "hat", "x-x-x-xxx-x-x-x-" } } } },
        { L"\\b(amapiano|log drum)\\b", {}, { "Log drum roll", "amapiano", 112, .12, { { "kick", "x---x---x---x---" }, { "shaker", "xxxxxxxxxxxxxxxx" }, { "rim", "--x--x----x--x--" }, { "clap", "----x-------x---" } } } },
        { L"\\b(disco|nu.?disco)\\b", {}, { "Disco strut", "disco", 118, 0, { { "kick", "x---x---x---x---" }, { "clap", "----x-------x---" }, { "openhat", "--x---x---x---x-" }, { "hat", "xx-xxx-xxx-xxx-x" } } } },
        { L"\\bfunk(y)?\\b", {}, { "Tight funk", "funk", 104, .1, { { "kick", "x--x------x--x--" }, { "snare", "----x--5-5--x---" }, { "hat", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\b(rock|punk|indie|alternative|grunge)\\b", {}, { "Straight rock", "rock", 124, 0, { { "kick", "x-------x-x-----" }, { "snare", "----x-------x---" }, { "hat", "x-x-x-x-x-x-x-x-" }, { "crash", "x---------------" } } } },
        { L"\\bmetal\\b", {}, { "Double kick", "metal", 160, 0, { { "kick", "x-x-x-xxx-x-x-xx" }, { "snare", "----x-------x---" }, { "crash", "x-------x-------" } } } },
        { L"\\b(r ?(&|n|and) ?b|rnb|neo.?soul|soul)\\b", {}, { "Slow pocket", "R&B", 74, .2, { { "kick", "x------x--x-----" }, { "snare", "----x-------x---" }, { "hat", "x-x-x-xxx-x-x-x-" } } } },
        { L"\\b(synth.?wave|retro.?wave|80'?s|eighties)\\b", {}, { "Night drive", "synthwave", 100, 0, { { "kick", "x---x---x---x---" }, { "snare", "----x-------x---" }, { "hat", "xxxxxxxxxxxxxxxx" } } } },
        { L"\\b(hyper.?pop|glitch.?core)\\b", {}, { "Sugar rush", "hyperpop", 160, 0, { { "kick", "x--x--x-x--x--x-" }, { "clap", "----x-------x---" }, { "hat", "xxx-xxx-xxx-xxxx" } } } },
        { L"\\bpop\\b", {}, { "Radio pop", "pop", 112, 0, { { "kick", "x-----x-x-------" }, { "clap", "----x-------x---" }, { "hat", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\b(reggae|dub|one.?drop|ska)\\b", {}, { "One drop", "reggae", 76, .15, { { "kick", "--------x-------" }, { "rim", "--------x-------" }, { "hat", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\b(bossa|samba|brazil(ian)?)\\b", {}, { "Bossa stroll", "bossa nova", 130, 0, { { "kick", "x--xx--xx--xx--x" }, { "rim", "x--x--x---x--x--" }, { "shaker", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\bjazz(y)?\\b(?! (piano|keys|chords?|guitar|bass|melody|sax\\w*|trumpet|lead|rhodes|organ))", {}, { "Ride and brush", "jazz", 120, .5, { { "ride", "x---x-x-x---x-x-" }, { "hat", "----x-------x---" }, { "kick", "5-------5-------" } } } },
        { L"\\b(trance|euro.?dance|hard.?style)\\b", {}, { "Uplift", "trance", 138, 0, { { "kick", "x---x---x---x---" }, { "clap", "----x-------x---" }, { "openhat", "--x---x---x---x-" }, { "hat", "xxxxxxxxxxxxxxxx" } } } },
        { L"\\b(ambient|cinematic|film|soundtrack|epic|orchestral)\\b", {}, { "Slow swell", "cinematic", 80, 0, { { "tom", "x-------x--x----" }, { "crash", "x---------------" } } } },
        { L"\\b(country|folk|americana|bluegrass)\\b", {}, { "Front porch", "country", 108, .1, { { "kick", "x-------x-------" }, { "snare", "----x-------x---" }, { "hat", "x-x-x-x-x-x-x-x-" } } } },
        { L"\\b(d ?(&|n|and) ?b|dnb|drum (and|&|n|'n'?) bass|jungle|break.?beats?|breaks|liquid)\\b", "drum and bass" },
        { L"\\b(reggaeton|dembow|latin|perreo|dancehall|moombahton)\\b", "reggaeton" },
        { L"\\b(techno|warehouse|industrial|rave|acid)\\b", "techno" },
        { L"\\b(afro.?beats?|afro)\\b", "afro" },
        { L"\\b(lo.?fi|chill(ed|out)?|study|relax(ed|ing)?|calm|mellow|laid.?back)\\b", "lofi" },
        { L"\\b(trap|rage|atl|plugg)\\b", "trap" },
        { L"\\b(boom.?bap|hip.?hop|rap|old.?school|90'?s)\\b", "hip hop" },
        { L"\\b(house|edm|dance|club|four on the floor|4 on the floor|party)\\b", "house" },
    };
    return g;
}
const Style* styleOfTag (const juce::String& tag) // ("lofi chill" -> "lofi")
{
    for (auto& s : genreStyles())
        if (s.id == tag || tag.startsWith (s.id))
            return &s;
    return nullptr;
}
bool namesGenre (const juce::String& t)
{
    return std::any_of (genres().begin(), genres().end(), [&t] (auto& g) { return has (t, g.re); });
}
// "a sad beat", "a hard type beat": a kind of music it could be
const Style* styleForMood (const juce::String& t, juce::Random& rnd)
{
    static const std::vector<std::pair<const wchar_t*, juce::StringArray>> moods {
        { L"\\b(sad(der)?|emotional|heartbreak|melancholy|lonely|depress\\w*|cry(ing)?|pain)\\b", { "melodic trap", "trap soul", "cloud rap", "grand ballad" } },
        { L"\\b(hard(er)?|aggressive|angry|evil|menacing|street|gangsta|violent|heavy)\\b", { "dark trap", "ny drill", "uk drill", "memphis", "rage" } },
        { L"\\b(dark(er)?|scary|spooky|creepy|horror|sinister|eerie)\\b", { "dark trap", "memphis", "uk drill", "trip hop" } },
        { L"\\b(chill(ed)?|calm|relax\\w*|mellow|sleepy|study|cozy|lazy|night)\\b", { "lofi", "cloud rap", "neo soul", "trap soul" } },
        { L"\\b(happy|happier|sunny|summer|fun|cheerful|bright|uplifting|feel.?good)\\b", { "neptunes", "afrobeats", "disco", "dance pop" } },
        { L"\\b(energetic|hype|party|workout|gym|fast)\\b", { "rage", "jersey club rap", "tech house", "big room" } },
        { L"\\b(dreamy|spac(e|ey|y)|floaty|ethereal|atmospheric)\\b", { "cloud rap", "downtempo", "future bass" } },
        { L"\\b(sexy|romantic|love|smooth|sensual)\\b", { "trap soul", "90s rnb", "neo soul" } },
        { L"\\btype beats?\\b", { "melodic trap", "dark trap", "rage", "jerk", "plugg", "detroit", "soul sample" } } };
    std::vector<const Style*> fits;
    for (auto& [re, ids] : moods)
        if (fits.empty() && has (t, re))
            for (auto& s : mapStyles())
                if (ids.contains (s.id))
                    fits.push_back (&s);
    return fits.empty() ? nullptr : pick (fits, rnd);
}
// "Rage" in the middle of a sentence is "rage"; "UK drill" and "Memphis rap" stay
juce::String inSentence (const juce::String& kind)
{
    static const juce::StringArray places { "Memphis", "Detroit", "Chicago", "Houston", "Atlanta", "Flint", "Jersey", "Baltimore", "Miami", "Philly", "Milwaukee", "Neptunes", "Timbaland", "Dilla", "Motown", "Brooklyn", "Bronx", "Bollywood", "Balkan", "Celtic",
                                            "Latin", "French", "German", "Italo", "Danish", "Nordic", "Brazilian", "Turkish", "Arabic", "Greek", "Japanese", "Korean", "Nashville", "Texas", "Delta", "West", "East", "New York", "Berlin", "Mexican", "Indian", "Irish", "African", "Goa", "Dutch" };
    const auto first = kind.upToFirstOccurrenceOf (" ", false, false);
    if (places.contains (first) || first.substring (1) != first.substring (1).toLowerCase())
        return kind;
    return kind.substring (0, 1).toLowerCase() + kind.substring (1);
}
// a rhythm of one or two bars, over and over
juce::String tiled (const juce::String& steps, int len)
{
    return steps.isEmpty() ? juce::String() : juce::String::repeatedString (steps, (len + steps.length() - 1) / steps.length()).substring (0, len);
}
// `like`: an artist or a song to go by
Beat beatFor (const juce::String& t, juce::Random& rnd, const Style* like = nullptr)
{
    const auto& grooves = model::SoundCatalog::builtInGrooves();
    const auto of = [] (const model::SoundCatalog::Groove& g)
    {
        Beat b { g.name, g.tag, g.bpm, g.swing, {} };
        for (auto& [s, st] : g.parts)
            b.parts.emplace_back (s, st);
        return b;
    };
    auto b = of (pick (grooves, rnd));
    for (auto& g : genres())
        if (has (t, g.re))
        {
            if (g.tag.isEmpty())
                b = g.beat;
            else
                for (auto& x : grooves)
                    if (x.tag.contains (g.tag))
                    {
                        b = of (x);
                        break;
                    }
            break;
        }
    // one of the style's rhythms, at its speed
    if (const auto* s = like != nullptr ? like : styleOfTag (b.tag))
    {
        if (like != nullptr)
        {
            b.name = like->name + (like->name.endsWithIgnoreCase ("style") ? "" : like->kind == like->name ? " beat" : " style");
            b.tag = like->kind.isNotEmpty() ? inSentence (like->kind) : like->genre;
            b.bpm = std::round (like->lo + rnd.nextDouble() * (like->hi - like->lo));
            b.swing = like->swing >= 0 ? like->swing : b.swing;
        }
        // (the groove it's named after comes up as often as each of the others)
        if (const int k = rnd.nextInt (static_cast<int> (s->grooves.size()) + (like != nullptr ? 0 : 1)); k < static_cast<int> (s->grooves.size()))
            b.parts = s->grooves[static_cast<size_t> (k)];
        else
            for (auto& [role, st] : s->grooves.front())
                if (role == "bass")
                    b.parts.emplace_back (role, st);
        for (auto it = b.parts.begin(); it != b.parts.end();)
            if (it->first == "bass" || it->first == "chords" || it->first == "lead")
            {
                (it->first == "bass" ? b.bass : it->first == "chords" ? b.chords : b.lead) = it->second;
                it = b.parts.erase (it);
            }
            else
                ++it;
    }
    std::wsmatch m;
    const std::wstring w (t.toWideCharPointer());
    if (std::regex_search (w, m, std::wregex (LR"((\d{2,3})\s*bpm|\b(?:at|tempo(?: of)?|bpm(?: of)?) (\d{2,3})\b(?! ?(?:%|percent|bars?)))")))
        b.bpm = juce::jlimit (40, 240, std::stoi (m.str (1).empty() ? m.str (2) : m.str (1)));
    else if (has (t, L"\\b(slow)\\b"))
        b.bpm = std::round (b.bpm * .85);
    else if (has (t, L"\\b(fast|energetic|hype)\\b"))
        b.bpm = std::round (std::min (200.0, b.bpm * 1.1));
    return b;
}

// one chord: its notes, as semitones from C (0..), and its name
struct Chord
{
    std::vector<int> notes; // the root first, 0..23
    juce::String name;
};

struct Request
{
    juce::String t;     // lower case
    int key = 9;
    juce::String scale = "minor";
    int bars = 0;       // 0: not said
    juce::String sound; // the instrument asked for (a sound's id), if any
    juce::String lead, chordSound, bass; // and for each part, when several are asked for ("a flute melody and an 808")
    juce::StringArray without;          // drums left out ("no hats")
    bool sevenths = false, into = false; // into: the pattern that is open, not a new one
    std::vector<Chord> chords;
    // how a style plays it
    const Style* style = nullptr;
    juce::String bassRhythm, chordRhythm, leadRhythm;
    bool feels (const char* word) const { return style != nullptr && juce::StringArray::fromTokens (style->feel, " ", "").contains (word); }
    juce::String keyName() const { return model::noteNames()[static_cast<size_t> (key)] + " " + scale; }
};

Chord chordOn (const Request& r, int degree)
{
    const auto* p = model::scaleSteps (r.scale);
    const auto& sc = p != nullptr && p->size() == 7 ? *p : *model::scaleSteps (r.scale.contains ("major") ? "major" : "minor");
    const auto at = [&] (int d) { return r.key + sc[static_cast<size_t> (d % 7)] + 12 * (d / 7); };
    Chord c;
    for (int k = 0; k < (r.sevenths ? 4 : 3); ++k)
        c.notes.push_back (at (degree + 2 * k));
    const int third = c.notes[1] - c.notes[0], fifth = c.notes[2] - c.notes[0];
    c.name = model::noteNames()[static_cast<size_t> (c.notes[0] % 12)] + (fifth == 6 ? "dim" : third == 3 ? "m" : "");
    if (r.sevenths)
        c.name << (c.notes[3] - c.notes[0] == 11 ? "maj7" : "7");
    if (c.notes[0] >= 12)
        for (auto& n : c.notes)
            n -= 12;
    return c;
}

// chords by name ("Am F C G", "Dm7 - G7 - Cmaj7") or by number ("ii V I", "1 5 6 4")
std::vector<Chord> chordsNamed (const juce::String& raw, const Request& r)
{
    std::vector<Chord> best, run;
    auto s = raw.replaceCharacters (",-|>/", "     ").replace (" to ", " ").replace (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), " ");
    const auto tokens = juce::StringArray::fromTokens (s, " ", "");
    static const std::wregex named (LR"(^([A-G])(#|b)?(maj7|maj|min7|min|m7|m|7|dim|aug|sus2|sus4|add9|6)?$)");
    static const std::map<juce::String, std::vector<int>> shapes { { "", { 0, 4, 7 } }, { "maj", { 0, 4, 7 } }, { "m", { 0, 3, 7 } }, { "min", { 0, 3, 7 } }, { "7", { 0, 4, 7, 10 } }, { "maj7", { 0, 4, 7, 11 } },
                                                                   { "m7", { 0, 3, 7, 10 } }, { "min7", { 0, 3, 7, 10 } }, { "dim", { 0, 3, 6 } }, { "aug", { 0, 4, 8 } }, { "sus2", { 0, 2, 7 } }, { "sus4", { 0, 5, 7 } },
                                                                   { "add9", { 0, 4, 7, 14 } }, { "6", { 0, 4, 7, 9 } } };
    for (auto& k : tokens)
    {
        std::wsmatch m;
        const std::wstring w (k.toWideCharPointer());
        if (std::regex_match (w, m, named))
        {
            int root = *model::keyIndex (juce::String (m.str (1).c_str()));
            root = (root + (m.str (2) == L"#" ? 1 : m.str (2) == L"b" ? 11 : 0)) % 12;
            Chord c;
            for (int i : shapes.at (juce::String (m.str (3).c_str())))
                c.notes.push_back (root + i);
            c.name = k;
            run.push_back (c);
            if (run.size() > best.size())
                best = run;
        }
        else
            run.clear();
    }
    if (best.size() >= (has (raw.toLowerCase(), L"\\b(chords?|progression)\\b") ? 2u : 3u))
        return best;
    // numbers: in the key
    static const juce::StringArray roman { "i", "ii", "iii", "iv", "v", "vi", "vii" };
    const auto numbers = [&] (std::function<int (const juce::String&)> degree)
    {
        std::vector<Chord> longest, now;
        for (auto& k : tokens)
            if (const int d = degree (k.toLowerCase()); d >= 0)
            {
                now.push_back (chordOn (r, d));
                if (now.size() > longest.size())
                    longest = now;
            }
            else
                now.clear();
        return longest;
    };
    if (auto a = numbers ([] (const juce::String& k) { return roman.indexOf (k); }); a.size() >= 3)
        return a;
    if (has (raw.toLowerCase(), L"\\b(chords?|progression)\\b|^[1-7]([ ,-]+[1-7]){2,}( in .*)?$"))
        if (auto a = numbers ([] (const juce::String& k) { return k.length() == 1 && k[0] >= '1' && k[0] <= '7' ? static_cast<int> (k[0] - '1') : -1; }); a.size() >= 3)
            return a;
    return {};
}

Request read (const juce::String& q, const juce::var& S, juce::Random& rnd, const Style* style = nullptr)
{
    Request r;
    r.style = style;
    r.t = q.toLowerCase();
    const auto heard = songKey (S); // (set, or what the notes there are in)
    const bool proj = heard.known;
    r.key = heard.root;
    r.scale = heard.scale;
    // a mood says major or minor
    const bool sad = has (r.t, L"\\b(sad(der)?|dark(er)?|emotional|melanchol(y|ic)|moody|evil|scary|creepy|angry|aggressive|menacing|mysterious|eerie|lonely|heartbr(eak|oken)|gloomy|haunt(ing|ed)|minor|cold|tense|serious)\\b");
    const bool happy = has (r.t, L"\\b(happy|happier|bright|uplifting|cheerful|joy(ful)?|sunny|fun|euphoric|hopeful|summer|positive|cute|playful|triumphant|major|feel.?good|wholesome)\\b");
    if (sad != happy)
    {
        const bool major = r.scale == "major" || r.scale == "mixolydian" || r.scale == "major pentatonic";
        if (happy && ! major)
        {
            r.key = proj ? (r.key + 3) % 12 : 0; // (the same notes, brighter)
            r.scale = "major";
        }
        else if (sad && major)
        {
            r.key = (r.key + 9) % 12;
            r.scale = "minor";
        }
    }
    std::wsmatch m;
    const std::wstring w (r.t.toWideCharPointer());
    static const std::wregex modes (LR"(\b([a-g])\s*(#|sharp|b|flat)?\s*(dorian|phrygian|mixolydian|harmonic minor|major pentatonic|minor pentatonic)\b)");
    if (std::regex_search (w, m, modes))
    {
        const auto acc = m.str (2);
        r.key = (*model::keyIndex (juce::String (m.str (1).c_str()).toUpperCase()) + (acc == L"#" || acc == L"sharp" ? 1 : acc.empty() ? 0 : -1) + 12) % 12;
        r.scale = juce::String (m.str (3).c_str());
    }
    else if (const auto kf = keyFrom (r.t))
    {
        r.key = kf->first;
        r.scale = kf->second;
    }
    // a style's own: the song's key, or major or minor as it usually is
    else if (style != nullptr && sad == happy && style->scale.isNotEmpty())
    {
        if (style->key >= 0)
            r.key = style->key;
        else if (! proj)
        {
            static const std::vector<int> minorKeys { 9, 4, 0, 5, 7, 2, 6, 1, 11 }, majorKeys { 0, 7, 5, 2, 9, 3, 8, 10 };
            r.key = pick (style->scale == "major" ? majorKeys : minorKeys, rnd);
        }
        else if (const bool major = r.scale.contains ("major"), wanted = style->scale == "major"; major != wanted)
            r.key = (r.key + (wanted ? 3 : 9)) % 12; // (the same notes)
        if (style->key >= 0 || ! proj || r.scale.contains ("major") != (style->scale == "major"))
            r.scale = style->scale;
    }
    r.sevenths = (r.feels ("sevenths") && ! has (r.t, L"\\b(simple|basic|triads?)\\b")) || has (r.t, L"\\b(jazz(y|ier)?|neo.?soul|lush|7ths?|sevenths?|rich|lo.?fi|r ?(&|n) ?b|rnb|soul(ful)?|bossa|warm)\\b");
    if (std::regex_search (w, m, std::wregex (LR"(\b(\d+)\s*[- ]?bars?\b)")))
        r.bars = std::stoi (m.str (1)) >= 3 ? 4 : std::stoi (m.str (1));
    r.into = has (r.t, L"^(add|put|throw|layer)\\b|\\b(on top|over (it|this|that|the (beat|drums))|to (this|the|my) (pattern|beat|loop|drums)|in this pattern|underneath|under (it|this|the beat))\\b");
    // the instrument
    static const std::vector<std::pair<const wchar_t*, const char*>> names {
        { L"\\bgrand piano\\b", "real-grand" }, { L"\\b(rhodes|electric piano|e.?piano)\\b", "real-rhodes" }, { L"\\bpiano\\b", "real-grand" }, { L"\\borgan\\b", "organ" }, { L"\\bharpsichord\\b", "harpsichord" },
        { L"\\b(electric guitar)\\b", "electric guitar" }, { L"\\bguitar\\b", "spanish guitar" }, { L"\\b(upright|double) bass\\b", "double bass" }, { L"\\b(bass guitar)\\b", "fingered bass guitar" }, { L"\\b808s?\\b", "808" },
        { L"\\bviolins?\\b", "violin" }, { L"\\bcellos?\\b", "cello" }, { L"\\bstrings\\b", "strings" }, { L"\\btrumpets?\\b", "trumpet" }, { L"\\btrombones?\\b", "trombone" }, { L"\\bsax(ophone)?s?\\b", "sax" },
        { L"\\bbrass\\b", "brass" }, { L"\\b(french )?horns?\\b", "french horn" }, { L"\\bflutes?\\b", "flute" }, { L"\\bclarinets?\\b", "clarinet" }, { L"\\boboes?\\b", "oboe" }, { L"\\bharmonica\\b", "harmonica" },
        { L"\\bmarimba\\b", "marimba" }, { L"\\b(vibraphone|vibes)\\b", "vibraphone" }, { L"\\bxylophone\\b", "xylophone" }, { L"\\bkalimba\\b", "kalimba" }, { L"\\bsteel ?drums?\\b", "steel drum" }, { L"\\bbells?\\b", "bell" },
        { L"\\bharp\\b", "harp" }, { L"\\bukulele\\b", "ukulele" }, { L"\\bbanjo\\b", "banjo" }, { L"\\bplucks?\\b", "pluck" }, { L"\\bchoir\\b", "choir" }, { L"\\bpads?\\b", "pad" }, { L"\\bkeys\\b", "keys" }, { L"\\b(saw|synth)( lead)?\\b", "lead" } };
    auto left = std::wstring (r.t.toWideCharPointer());
    for (auto& [re, sound] : names)
    {
        std::wsmatch at;
        if (! std::regex_search (left, at, std::wregex (re)))
            continue;
        const auto id = model::findSound (sound);
        const juce::String before (at.prefix().str().c_str()), after (at.suffix().str().c_str());
        const juce::String name (sound);
        if (r.sound.isEmpty())
            r.sound = id;
        // what it is to play: "a flute melody", "chords on a rhodes", "an 808"
        constexpr auto to = L"\\b(on|with|using|played (on|by)|for|from)( an?| the| some)?( \\w+)? *$";
        const bool on = has (before, to);
        if (has (after, L"^( \\w+)? *(bass|bass ?line)\\b") || name == "808" || name.contains ("bass") || (on && has (before, L"\\bbass( ?line)?( \\w+)? (on|with|using|played (on|by)|for|from)( an?| the| some)?( \\w+)? *$")))
            r.bass = r.bass.isEmpty() ? id : r.bass;
        else if (has (after, L"^( \\w+)? *(chords?|progression|harmon(y|ies)|stabs?)\\b") || (on && has (before, L"\\b(chords?|progression)( \\w+)? (on|with|using|played (on|by)|for|from)( an?| the| some)?( \\w+)? *$")))
            r.chordSound = r.chordSound.isEmpty() ? id : r.chordSound;
        else if (r.lead.isEmpty())
            r.lead = id;
        for (auto i = at.position (0); i < at.position (0) + at.length (0); ++i) // ("electric piano" isn't also a piano)
            left[static_cast<size_t> (i)] = L'_';
    }
    // the chords everything follows
    r.chords = chordsNamed (q, r);
    if (r.chords.empty())
    {
        const bool major = r.scale == "major" || r.scale == "mixolydian" || r.scale == "major pentatonic";
        for (int d : style != nullptr && ! style->chords.empty() && (rnd.nextInt (4) > 0 || style->lo > 0) ? pick (style->chords, rnd) : prog (major ? "major" : "minor", rnd))
            r.chords.push_back (chordOn (r, d));
    }
    if (r.chords.size() > 8)
        r.chords.resize (8);
    return r;
}

juce::String soundName (const juce::String& id)
{
    const auto* s = model::SoundCatalog::builtIn().find (id);
    return s != nullptr ? s->name : id;
}
// how long each chord lasts, in steps, when they fill `len`
double stepsEach (const Request& r, int len) { return static_cast<double> (len) / static_cast<double> (r.chords.size()); }

juce::Array<juce::var> chordNotes (const Request& r, int len)
{
    juce::Array<juce::var> notes;
    const double each = stepsEach (r, len);
    const bool held = has (r.t, L"\\b(long|held|sustained|slow|ambient|pads?|simple)\\b") && ! has (r.t, L"\\b(stabs?|chops?|short|rhythmic|bouncy)\\b");
    const bool offbeat = ! held && (r.feels ("offbeat") || has (r.t, L"\\b(off.?beat|stabs?|chops?|skank)\\b")), pulse = ! held && (r.feels ("pulse") || has (r.t, L"\\b(pulsing|rhythmic|driving|bouncy)\\b")),
               broken = ! held && (r.feels ("broken") || has (r.t, L"\\b(broken|picked|strummed|finger.?picked)\\b"));
    // a style's own rhythm: short stabs when there are many, held when there are few
    std::vector<int> hits;
    for (int s = 0; s < len && r.chordRhythm.isNotEmpty(); ++s)
        if (r.chordRhythm[s % r.chordRhythm.length()] != '-')
            hits.push_back (s);
    const double most = static_cast<double> (hits.size()) * 16 / len >= 3.5 ? 1.75 : static_cast<double> (hits.size()) * 16 / len >= 2.5 ? 3.5 : 64;
    std::vector<int> before; // each chord as close as can be to the last one
    for (size_t i = 0; i < r.chords.size(); ++i)
    {
        std::vector<int> p;
        for (int n : r.chords[i].notes)
            p.push_back (48 + n + (r.chords[i].notes[0] < 5 ? 12 : 0));
        if (r.style != nullptr && ! before.empty())
        {
            const auto middle = [] (const std::vector<int>& v) { double m = 0; for (int x : v) m += x; return m / static_cast<double> (v.size()); };
            for (int turn = 0; turn < 4; ++turn)
            {
                std::sort (p.begin(), p.end());
                if (middle (p) - middle (before) > 2.5)
                    p.back() -= 12;
                else if (middle (p) - middle (before) < -2.5)
                    p.front() += 12;
            }
            std::sort (p.begin(), p.end());
        }
        before = p;
        const double s = static_cast<double> (i) * each;
        const auto hit = [&] (double at, double l, double v)
        {
            if (at < each)
                for (int n : p)
                    notes.add (note (n, s + at, std::min (l, each - at), v));
        };
        if (! hits.empty())
        {
            for (size_t h = 0; h < hits.size(); ++h)
                if (hits[h] >= s && hits[h] < s + each)
                {
                    const auto c = r.chordRhythm[hits[h] % r.chordRhythm.length()];
                    const double v = c == 'x' ? .78 : c == 'o' ? .5 : std::max (.3, (c - '0') / 9.0);
                    hit (hits[h] - s, std::min (most, (h + 1 < hits.size() ? hits[h + 1] : len) - static_cast<double> (hits[h])), v);
                }
        }
        else if (offbeat)
            for (double b = 0; b < each; b += 4)
                hit (b + 2, 1.5, b == 0 ? .8 : .68);
        else if (pulse)
            for (double b = 0; b < each; b += 2)
                hit (b, 1.75, juce::exactlyEqual (std::fmod (b, 4), 0.0) ? .76 : .6);
        else if (broken)
            for (int k = 0; k * 2 < each; ++k)
            {
                static constexpr int order[] = { 0, 2, 1, 2, 0, 1, 2, 1 };
                const auto n = p[static_cast<size_t> (order[k % 8]) % p.size()];
                notes.add (note (n, s + k * 2, std::min (4.0, each - k * 2), k % 4 == 0 ? .78 : .62));
            }
        else
            hit (0, each, .75);
    }
    return notes;
}
juce::Array<juce::var> bassNotes (const Request& r, int len, juce::Random& rnd)
{
    juce::Array<juce::var> notes;
    const double each = stepsEach (r, len);
    // a style's rhythm: the root, with an octave or a fifth here and there
    if (r.bassRhythm.isNotEmpty() && ! has (r.t, L"\\b(simple|long|slow|sustained|held|ambient|minimal|walking|rolling|driving|fast|busy|galloping)\\b") && ! r.feels ("walking"))
    {
        std::vector<int> at;
        for (int s = 0; s < len; ++s)
            if (r.bassRhythm[s % r.bassRhythm.length()] != '-')
                at.push_back (s);
        const bool octaves = r.feels ("octaves"), let = r.feels ("follow") || r.feels ("simple"), glide = r.feels ("glide");
        const int twist = rnd.nextInt (4);
        for (size_t i = 0; i < at.size(); ++i)
        {
            const int s = at[i], next = i + 1 < at.size() ? at[i + 1] : len;
            const size_t k = std::min (r.chords.size() - 1, static_cast<size_t> (s / each));
            const auto& c = r.chords[k].notes;
            const int root = 24 + (c[0] + 3) % 12 + 9;
            int up = octaves ? (i % 2 == 1 ? 12 : 0) : 0;
            if (! octaves && s % 16 >= 10 && s % 4 != 0) // (the end of a bar moves)
                up = twist == 0 ? 12 : twist == 1 ? c[2] - c[0] : twist == 2 && s % 32 >= 16 ? 12 : 0;
            const double end = std::min<double> (next, (static_cast<double> (k) + 1) * each);
            const double l = std::max (1.0, std::min (let ? 12.0 : 3.0, end - s) - (let ? 0 : .25));
            notes.add (note (root + up, s, glide && up != 0 ? l + .5 : l, s % 8 == 0 ? .92 : .78));
        }
        if (! notes.isEmpty())
            return notes;
    }
    const bool simple = has (r.t, L"\\b(simple|long|slow|sub|808s?|sustained|held|ambient|minimal)\\b"), rolling = has (r.t, L"\\b(rolling|driving|techno|trance|fast|busy|synth.?wave|acid|galloping)\\b");
    const bool walking = has (r.t, L"\\b(walking|jazz(y)?|swing)\\b") || r.feels ("walking");
    for (size_t i = 0; i < r.chords.size(); ++i)
    {
        const int root = 24 + (r.chords[i].notes[0] + 3) % 12 + 9; // A1 and up
        const double s = static_cast<double> (i) * each;
        const auto at = [&] (double from, double l, int up, double v)
        {
            if (from < each)
                notes.add (note (root + up, s + from, std::min (l, each - from), v));
        };
        const auto& c = r.chords[i].notes;
        for (double b = 0; b < each; b += 8)
        {
            if (simple)
                at (b, 7, 0, .9);
            else if (rolling)
                for (int k = 0; k < 4; ++k)
                    at (b + k * 2, 1.5, k == 3 ? 12 : 0, k == 0 ? .9 : .7);
            else if (walking)
            {
                at (b, 4, 0, .85);
                at (b + 4, 4, c[b >= 8 ? 2 : 1] - c[0], .75);
            }
            else
            {
                at (b, 3, 0, .9);
                at (b + 3, 1, 0, .6);
                at (b + 6, 2, 12, .7);
            }
        }
    }
    return notes;
}
juce::Array<juce::var> melodyNotes (const Request& r, int len, juce::Random& rnd)
{
    const auto* found = model::scaleSteps (r.scale);
    const auto& sc = found != nullptr ? *found : *model::scaleSteps ("minor");
    const int size = static_cast<int> (sc.size());
    static const std::vector<std::vector<int>> usual { { 0, 2, 3, 6, 8, 10, 12 }, { 0, 3, 6, 8, 11, 12, 14 }, { 0, 2, 4, 6, 7, 10, 12, 14 }, { 0, 1, 4, 6, 8, 9, 12 }, { 0, 4, 6, 7, 8, 12, 14 }, { 2, 4, 6, 10, 12, 14 }, { 0, 3, 4, 7, 8, 11, 12 }, { 0, 2, 6, 8, 11, 14 } };
    static const std::vector<std::vector<int>> calm { { 0, 6, 8, 12 }, { 0, 4, 10 }, { 0, 3, 8, 14 }, { 0, 6, 12 }, { 2, 6, 8 }, { 0, 8, 11 } };
    static const std::vector<std::vector<int>> busy { { 0, 1, 2, 4, 6, 7, 8, 10, 11, 12, 14 }, { 0, 2, 3, 4, 6, 8, 9, 10, 12, 13, 14, 15 } };
    const bool slow = has (r.t, L"\\b(simple|slow|calm|sparse|minimal|long|ambient|sad|emotional|gentle)\\b") || (r.feels ("sparse") && rnd.nextInt (3) > 0), fast = has (r.t, L"\\b(fast|busy|complex|energetic|crazy|virtuos)\\b") || (r.feels ("busy") && rnd.nextInt (3) > 0);
    // the style's own rhythm, of one bar or two; the phrase starts again after it
    std::vector<std::vector<int>> bars;
    for (int s = 0; s < r.leadRhythm.length(); ++s)
    {
        if (s % 16 == 0)
            bars.emplace_back();
        if (r.leadRhythm[s] != '-')
            bars.back().push_back (s % 16);
    }
    const bool own = std::any_of (bars.begin(), bars.end(), [] (auto& b) { return ! b.empty(); });
    if (! own)
        bars = { pick (fast ? busy : slow ? calm : usual, rnd) };
    const int phrase = static_cast<int> (bars.size());
    const int root = 60 + r.key - (r.key > 7 ? 12 : 0) + (has (r.t, L"\\bhigh\\b") ? 12 : has (r.t, L"\\b(low|deep)\\b") ? -12 : 0);
    juce::Array<juce::var> notes;
    int deg = pick (std::vector<int> { 0, 2, 4 }, rnd);
    std::vector<std::vector<int>> first (bars.size()); // the first phrase's degrees: later ones echo them, with another ending
    for (int bar = 0; bar * 16 < len; ++bar)
    {
        const auto& rhythm = bars[static_cast<size_t> (bar % phrase)];
        auto& echo = first[static_cast<size_t> (bar % phrase)];
        for (size_t i = 0; i < rhythm.size(); ++i)
        {
            if (bar >= phrase && (i + 2 < rhythm.size() || bar % phrase < phrase - 1))
                deg = echo[i];
            else if (i > 0 || bar > 0)
            {
                // (close steps, and the same note again: a line, not a scatter)
                const int st = own ? pick (std::vector<int> { -2, -1, -1, 0, 0, 1, 1, 2, i % 3 == 0 ? 3 : 0, i % 3 == 0 ? -3 : -1 }, rnd) : pick (std::vector<int> { -2, -1, -1, 1, 1, 2, 0, 3, -3 }, rnd);
                int nd = deg + st;
                if (nd < 0 || nd > 9)
                    nd = deg - st;
                deg = juce::jlimit (0, 9, nd);
            }
            if (i == rhythm.size() - 1 && (bar % phrase == phrase - 1 || bar == 0))
                deg = pick (std::vector<int> { 0, 2, 4, size }, rnd);
            if (bar < phrase)
                echo.push_back (deg);
            const int next = i + 1 < rhythm.size() ? rhythm[i + 1] : 16, s = rhythm[i];
            if (r.style != nullptr && s % 8 == 0)
            {
                // on the strong beats, a note of the chord that sounds there
                const auto& c = r.chords[std::min (r.chords.size() - 1, static_cast<size_t> ((bar * 16 + s) / stepsEach (r, len)))].notes;
                const auto in = [&] (int d) { return std::any_of (c.begin(), c.end(), [&] (int n) { return (n - r.key - sc[static_cast<size_t> (d % size)]) % 12 == 0; }); };
                for (int off : { 0, -1, 1, -2, 2 })
                    if (deg + off >= 0 && deg + off <= 9 && in (deg + off))
                    {
                        deg += off;
                        break;
                    }
            }
            notes.add (note (root + sc[static_cast<size_t> (deg % size)] + 12 * (deg / size), bar * 16 + s, std::max (1, std::min (next - s, own ? 6 : slow ? 8 : 4)),
                             std::round ((.7 + rnd.nextDouble() * .25) * 100) / 100));
        }
    }
    return notes;
}
juce::Array<juce::var> arpNotes (const Request& r, int len)
{
    juce::Array<juce::var> notes;
    const double each = stepsEach (r, len);
    const int every = has (r.t, L"\\b(slow|8ths?|eighth)\\b") ? 2 : 1;
    const bool down = has (r.t, L"\\bdown\\b");
    for (int s = 0; s < len; s += every)
    {
        const auto& c = r.chords[std::min (r.chords.size() - 1, static_cast<size_t> (s / each))].notes;
        std::vector<int> up;
        for (int n : c)
            up.push_back (n);
        up.push_back (c[0] + 12);
        // up and back down
        const int n = static_cast<int> (up.size()), k = (s / every) % (2 * n - 2);
        const int i = k < n ? k : 2 * n - 2 - k;
        notes.add (note (60 + up[static_cast<size_t> (down ? n - 1 - i : i)] - (c[0] > 7 ? 12 : 0), s, every * .9, s % 4 == 0 ? .85 : .65));
    }
    return notes;
}

// ---------------------------------------------------------------------------
// which channel plays each part, and with which sound
std::vector<juce::String>& usedSounds() // the last ones picked: another request gets others
{
    static std::vector<juce::String> u; // (message thread only)
    return u;
}
const Style* styleNamed (const juce::String& t)
{
    for (auto& g : genres())
        if (has (t, g.re))
            return styleOfTag (g.tag.isEmpty() ? g.beat.tag : g.tag);
    return nullptr;
}
juce::String roleKind (const juce::String& role) // the kind of channel that can take it
{
    return role == "cowbell" || role == "tambourine" ? juce::String ("shaker") : role == "ride" || role == "china" ? juce::String ("crash") : role;
}
juce::String roleOfChannel (const juce::var& c)
{
    const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString());
    return s != nullptr ? roleOf (s->cat) : juce::String();
}
bool playsIn (const juce::var& c, const juce::var& pattern)
{
    const auto cell = js::get (js::get (pattern, "data"), js::get (c, "id").toString());
    if (js::get (cell, "notes").size() > 0)
        return true;
    if (const auto* st = js::get (cell, "steps").getArray())
        return std::any_of (st->begin(), st->end(), [] (auto& v) { return js::toNumber (v) > 0; });
    return false;
}
// one of a style's sounds for a role, not one of the last ones; `text`: "real", "synthetic"
juce::String soundLike (const Style& style, const juce::String& role, const juce::String& text, const juce::StringArray& there, juce::Random& rnd)
{
    const auto& cat = model::SoundCatalog::builtIn();
    const bool real = has (text, L"\\b(real|live|acoustic|organic|recorded)\\b"), synth = has (text, L"\\b(synthetic|electronic|digital)\\b");
    auto all = style.soundsFor (role);
    if (real || synth)
    {
        juce::StringArray fit;
        for (auto& id : all)
            if (const auto* x = cat.find (id); x != nullptr && x->id.startsWith ("real-") == real)
                fit.add (id);
        static const std::map<juce::String, juce::String> recorded { { "kick", "real-kick" }, { "snare", "real-snare" }, { "clap", "real-claps" }, { "hat", "real-hat" }, { "openhat", "real-hatopen" }, { "rim", "real-cross" },
                                                                     { "cowbell", "real-cowbell" }, { "shaker", "real-shaker" }, { "tambourine", "real-tamb" }, { "crash", "real-crash" }, { "ride", "real-ride" }, { "tom", "real-tomlow" },
                                                                     { "bass", "real-fbass" }, { "chords", "real-grand" }, { "lead", "real-nylon" } };
        if (fit.isEmpty() && real && recorded.count (role) > 0)
            fit.add (recorded.at (role));
        all = fit.isEmpty() ? all : fit;
    }
    auto& used = usedSounds();
    std::vector<juce::String> fresh, any;
    for (auto& id : all)
        if (cat.find (id) != nullptr)
        {
            any.push_back (id);
            if (! there.contains (id) && std::find (used.begin(), used.end(), id) == used.end())
                fresh.push_back (id);
        }
    if (any.empty())
        return model::findSound (role);
    const auto got = pick (fresh.empty() ? any : fresh, rnd);
    used.push_back (got);
    if (used.size() > 48)
        used.erase (used.begin());
    return got;
}

struct Voices
{
    const juce::var& S;
    juce::Random& rnd;
    juce::Array<juce::var>& acts;
    juce::String text;
    const Style* style = nullptr; // empty: nothing said about the kind of music
    bool into = false;            // the pattern that is open: with what is there
    juce::StringArray taken {}, names {};
    std::vector<std::pair<juce::String, juce::String>> added {}; // role, channel: new in the rack

    bool another = false; // "add a lead": a new one, though there is one

    juce::String of (const juce::String& role)
    {
        const auto kind = roleKind (role);
        std::vector<juce::var> same, unused;
        juce::StringArray there;
        int count = 0;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
            {
                ++count;
                there.add (js::get (c, "type").toString());
                if (roleOfChannel (c) != kind || taken.contains (js::get (c, "id").toString()))
                    continue;
                same.push_back (c);
                const auto* pats = js::get (S, "patterns").getArray();
                if (pats == nullptr || std::none_of (pats->begin(), pats->end(), [&c] (auto& p) { return playsIn (c, p); }))
                    unused.push_back (c);
            }
        const auto use = [&] (const juce::var& c)
        {
            const auto id = js::get (c, "id").toString();
            taken.add (id);
            names.addIfNotAlreadyThere (js::get (c, "name").toString());
            return id;
        };
        if (style == nullptr && ! another && ! same.empty())
        {
            // what is there: the one in this pattern, else one that plays somewhere
            for (auto& c : same)
                if (playsIn (c, model::curPat (S)))
                    return use (c);
            if (into || unused.size() < same.size())
                for (auto& c : same)
                    if (unused.size() == same.size() || std::none_of (unused.begin(), unused.end(), [&c] (auto& u) { return js::get (u, "id") == js::get (c, "id"); }))
                        return use (c);
        }
        const auto& by = style != nullptr ? *style : pick (genreStyles(), rnd);
        const auto palette = by.soundsFor (role);
        // two of the style's sounds are in the rack already: one of them, rather than ever more channels
        std::vector<juce::var> fitting;
        for (auto& c : same)
            if (palette.contains (js::get (c, "type").toString()))
                fitting.push_back (c);
        if (fitting.size() >= 2 || (count >= 24 && ! fitting.empty()))
            return use (pick (fitting, rnd));
        if (count >= 32 && ! same.empty())
            return use (pick (same, rnd));
        const auto sound = soundLike (by, role, text, there, rnd);
        names.addIfNotAlreadyThere (soundName (sound));
        if (! unused.empty()) // a channel nothing plays on: with a sound that fits
        {
            const auto id = js::get (unused.front(), "id").toString();
            taken.add (id);
            if (js::get (unused.front(), "type").toString() != sound)
                acts.add (obj ({ { "do", "sound" }, { "channel", id }, { "sound", sound } }));
            added.emplace_back (role, id);
            return id;
        }
        added.emplace_back (role, sound);
        return sound;
    }
    // levels and a little of the style's effects, for what is new in the rack
    void mix (const Style* by)
    {
        static const std::map<juce::String, std::pair<double, double>> levels { { "kick", { .8, 0 } }, { "snare", { .7, 0 } }, { "clap", { .66, 0 } }, { "hat", { .5, .15 } }, { "openhat", { .42, -.15 } }, { "rim", { .5, .2 } }, { "shaker", { .4, -.25 } },
                                                                                { "cowbell", { .45, .1 } }, { "tambourine", { .4, .25 } }, { "crash", { .4, -.1 } }, { "ride", { .4, .2 } }, { "china", { .35, .2 } }, { "tom", { .65, 0 } },
                                                                                { "bass", { .75, 0 } }, { "chords", { .5, 0 } }, { "lead", { .55, 0 } } };
        for (auto& [role, ch] : added)
        {
            auto a = obj ({ { "do", "mix" }, { "channel", ch } });
            if (const auto it = levels.find (role); it != levels.end())
            {
                js::set (a, "vol", it->second.first);
                js::set (a, "pan", it->second.second);
            }
            touches (by, role, a);
            acts.add (a);
        }
    }
    static bool touches (const Style* by, const juce::String& role, juce::var& a)
    {
        bool any = false;
        if (by != nullptr)
            for (auto& e : juce::StringArray::fromTokens (by->mix, "|", ""))
            {
                const auto w = juce::StringArray::fromTokens (e.trim(), " ", "");
                if (w[0] == role)
                    for (int i = 1; i + 1 < w.size(); i += 2)
                    {
                        js::set (a, w[i].toRawUTF8(), w[i + 1].getDoubleValue());
                        any = true;
                    }
            }
        return any;
    }
};

constexpr auto beatWord = L"\\b(beats?|drums?|grooves?|rhythms?|percussion|drum ?loops?)\\b";
constexpr auto chordWord = L"\\b(chords?|progressions?|harmon(y|ies))\\b";
constexpr auto bassWord = L"\\b(bass ?lines?|bass(?! (drum|guitar|house|music)))\\b";
constexpr auto melodyWord = L"\\b(melod(y|ies)|leads?|lead lines?|hooks?|tunes?|riffs?|solos?|top ?lines?|counter ?melody)\\b";
constexpr auto arpWord = L"\\b(arp|arps|arpeggios?|arpeggiat(ed|or))\\b";
constexpr auto wholeWord = L"\\b(something|anything|whatever|surprise me|a loop|an? idea|instrumental|(full|whole|complete|entire) (\\w+ ){0,2}(beat|loop|thing|pattern)|a bit of everything|jam|freestyle|banger)\\b";
constexpr auto songWord = L"\\b(songs?|tracks?|full arrangement|arrangement|whole song)\\b";
constexpr auto writeVerb = L"^(make|write|create|generate|compose|give me|gimme|cook up|cook|come up with|build|design|produce|do|start|get me|need|want|i need|i want|another|new|some|an?|surprise|improvise|freestyle|jam|drop (an?|some)|lay down|add|put|layer|throw in|play me|play an?|play some)\\b";

// `loose`: anything with one of the words will do (nothing else understood it)
std::optional<LocalReply> make (const juce::String& asked, const juce::var& S, juce::Random& rnd, bool loose)
{
    if (has (asked.toLowerCase(), L"^(put|place|add|drop|stick|use)\\b.*\\bpattern\\b.*\\b(song|playlist|arrangement|timeline)\\b"))
        return std::nullopt; // (a pattern there is, not new notes)
    // "a drill beat without a snare", "a chill beat, no hats"
    // an artist's or a song's style: "a beat like X" is one of the genre they're in, played their way
    const auto like = exampleIn (asked);
    auto q = like ? like->rest : asked;
    juce::StringArray without;
    bool noDrums = false, noBass = false, noChords = false, noMelody = false;
    {
        static const std::wregex no (L"[ ,]*\\b(?:and |but )?(?:without|with no|no|minus|except(?: for)?|leave out|skip)\\b (?:an? |any |the )?(.+?)(?= (?:with|in|at|on|that|and an?|then)\\b|$)", std::regex::ECMAScript | std::regex::icase);
        std::wstring w (q.toWideCharPointer());
        std::wsmatch m;
        for (int i = 0; i < 4 && std::regex_search (w, m, no) && m.position (0) > 0; ++i)
        {
            const auto x = juce::String (m.str (1).c_str()).toLowerCase();
            static const std::vector<std::pair<const wchar_t*, juce::StringArray>> parts { { L"\\bkicks?\\b", { "kick" } }, { L"\\bsnares?\\b", { "snare" } }, { L"\\bclaps?\\b", { "clap" } }, { L"\\bopen ?hats?\\b", { "openhat" } }, { L"\\b(hi.?)?hats?\\b", { "hat", "openhat" } },
                                                                                          { L"\\b(rims?|snaps?)\\b", { "rim" } }, { L"\\b(perc\\w*|shakers?)\\b", { "shaker", "cowbell", "rim" } }, { L"\\bcowbells?\\b", { "cowbell" } }, { L"\\b(cymbals?|crash(es)?)\\b", { "crash", "ride" } }, { L"\\btoms?\\b", { "tom" } } };
            bool known = false;
            for (auto& [re, ids] : parts)
                if (has (x, re))
                {
                    without.addArray (ids);
                    known = true;
                }
            const auto also = [&] (const wchar_t* re, bool& flag) { if (has (x, re)) known = flag = true; };
            also (L"\\bdrums?\\b", noDrums);
            also (L"\\b(bass( ?line)?|808s?)\\b", noBass);
            also (L"\\b(chords?|pads?)\\b", noChords);
            also (L"\\b(melod(y|ies)|leads?)\\b", noMelody);
            if (! known)
                break;
            w = m.prefix().str() + m.suffix().str();
        }
        q = juce::String (w.c_str()).trim();
    }
    // "with just a kick and hats"
    static const std::vector<std::pair<const wchar_t*, juce::StringArray>> kit { { L"\\bkicks?\\b", { "kick" } }, { L"\\bsnares?\\b", { "snare" } }, { L"\\bclaps?\\b", { "clap" } }, { L"\\bopen ?hats?\\b", { "openhat" } }, { L"\\b(hi.?)?hats?\\b", { "hat", "openhat" } }, { L"\\brims?\\b", { "rim" } }, { L"\\b(perc\\w*|shakers?)\\b", { "shaker" } }, { L"\\btoms?\\b", { "tom" } }, { L"\\b(cymbals?|crash(es)?|rides?)\\b", { "crash", "ride" } } };
    if (const auto only = q.toLowerCase().fromFirstOccurrenceOf (has (q.toLowerCase(), L"\\bwith just\\b") ? "with just" : has (q.toLowerCase(), L"\\bwith only\\b") ? "with only" : "\n", false, false); only.isNotEmpty())
    {
        juce::StringArray kept;
        for (auto& [re, ids] : kit)
            if (has (only, re))
                kept.addArray (ids);
        if (! kept.isEmpty())
            for (auto* s : { "kick", "snare", "clap", "hat", "openhat", "rim", "shaker", "tom", "crash", "ride", "cowbell" })
                if (! kept.contains (s))
                    without.add (s);
    }
    // ("kick drum" is one drum, not drums)
    const juce::String t (std::regex_replace (std::wstring (q.toLowerCase().toWideCharPointer()), std::wregex (L"\\b(kick|bass|snare|steel|log|tom) ?drums?\\b"), std::wstring (L"$1")).c_str());
    const bool dnb = has (t, L"\\b(drum (and|&|n) bass|bass (house|music))\\b");
    const auto rest = dnb ? juce::String (std::regex_replace (std::wstring (t.toWideCharPointer()), std::wregex (L"drum (and|&|n) bass|bass (house|music)"), std::wstring (L"dnb")).c_str()) : t;
    bool genre = false;
    for (auto& g : genres())
        genre = genre || has (t, g.re);
    bool wantBeat = has (rest, beatWord), wantChords = has (rest, chordWord), wantBass = has (rest, bassWord), wantMelody = has (rest, melodyWord);
    const bool wantArp = has (rest, arpWord);
    if (wantArp)
        wantMelody = wantChords = false;
    wantBeat = wantBeat && ! noDrums;
    wantBass = wantBass && ! noBass;
    const bool byName = ! chordsNamed (q, Request()).empty();
    wantChords = wantChords || (byName && ! wantBass && ! wantMelody && ! wantArp);
    const bool verb = has (t, writeVerb) || (like && has (t, L"\\b(beats?|types?|styles?|something|instrumental|melod(y|ies)|chords?|bass ?lines?|drums?|songs?|tracks?|loops?|vibes?|feel)\\b")), song = has (t, songWord) && verb && ! has (t, L"\\b(to|in|into|on|of) (the|this|my) (song|track)\\b") && ! has (t, L"\\bvocal|audio|sampler\\b");
    const bool whole = (like && ! wantArp && ! wantChords && ! wantBass && ! wantMelody && ! has (rest, L"\\b(drums?|grooves?|rhythms?|percussion|drum ?loops?)\\b"))
                    || (has (t, wholeWord) || (has (t, L"\\btype beats?\\b") && ! has (t, L"\\b(just|only) (the )?drums\\b")) || (genre && ! wantBeat && has (t, L"\\bloops?\\b"))) && ! wantChords && ! wantBass && ! wantMelody && ! wantArp;
    // "make the bass louder", "turn the drums down", "remove the melody" are for the commands
    const bool command = has (t, L"^(make|keep|get) (the|my|it|this|that|these|those|all|every)\\b|\\b(louder|quieter|softer|brighter|darker|wider|narrower|punchier|too|percent|volume|reverb|delay|echo|mute|unmute|solo|side.?chain|octave|faster|slower)\\b|\\d ?%"
                                 L"|^(add|put|need|want) .*\\b(to|on|in) (the|my) (bass|drums?|melody|lead|chords?|kick|snare|hats?|vocals?|pads?)\\b");
    const bool nounFirst = has (t, L"^((sad|happy|dark|chill|slow|fast|simple|jazzy|dreamy|epic|cool|nice|hard|emotional|real|live|trap|house|techno|drill|lofi|lo-fi|boom bap|hip hop|dnb|drum and bass|phonk|pop|rock|funk|funky|disco|reggaeton|afro|afrobeats?|piano|guitar|flute|"
                                   L"violin|strings|synth|bell|808) ?)*(beats?|drum ?beats?|drums|chords?|chord progression|progression|melod(y|ies)|bass ?lines?|bass|riff|hook|arp|arpeggio)( (in|on|with|for|at|like|using|over)\\b.*| [A-Ga-g1-7iv].*)?$");
    if (! loose && (command || ! (verb || nounFirst || byName)))
        return std::nullopt;
    if (loose && (has (t, L"\\b(record|import|export|save|open|delete|remove|rename|mute|louder|quieter)\\b")
                  || has (t, L"^(more|less|the|my|it|this|that|copy|duplicate|clone|go|select|move|fix|change|edit|split|merge|play|stop|loop|arrange|turn|set|use|swap|replace|put|keep)\\b")
                  || (has (t, L"^(make|get) (the|my|it|this|that)\\b") && ! genre && ! has (t, L"\\b(sad(der)?|happ(y|ier)|jazz(y|ier)|emotional|dreamy|new|different|simpler|busier)\\b"))))
        return std::nullopt;
    if (! (wantBeat || wantChords || wantBass || wantMelody || wantArp || whole || song))
    {
        if (loose ? (genre || has (t, L"\\bpattern\\b")) && verb : genre && verb && juce::StringArray::fromTokens (t, " ", "").size() <= 6 && ! has (t, L"\\b(piano|guitar|violin|flute|organ|sax|kick|snare|hat|pad|vocal|tempo|key)\\b"))
            wantBeat = true; // "give me some drill"
        else
            return std::nullopt;
    }

    const auto* style = like ? &like->style : styleNamed (t);
    // no kind of music named: one that suits the words, not just any
    const auto* mood = style == nullptr && (wantBeat || whole || song) && ! has (t, L"\\b(this|the|my) (pattern|loop|song|beat)\\b") ? styleForMood (t, rnd) : nullptr;
    if (mood != nullptr)
        style = mood;
    auto r = read (q, S, rnd, style);
    r.without = without;
    if (r.bass.isNotEmpty() && (wantBeat || wantChords || wantMelody) && ! noBass && ! has (t, L"^(add|put)\\b"))
        wantBass = true; // "with an 808"
    if (wantBeat && ! wantMelody && ! wantChords && ! wantArp && has (t, L"\\b(with|and|plus|,)\\b") && has (t, writeVerb) && ! r.into)
    {
        wantMelody = r.lead.isNotEmpty(); // "a trap beat with a flute"
        wantChords = r.chordSound.isNotEmpty();
    }
    LocalReply out;
    auto& acts = out.actions;
    const auto cur = model::curPat (S);
    if (r.into && wantBeat && ! has (t, L"\\b(this|the|my) (pattern|loop)\\b"))
        // "add drums": not over the drums that are there already
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && s->kind == "drum")
                    if (const auto* st = js::get (js::get (js::get (cur, "data"), js::get (c, "id").toString()), "steps").getArray())
                        for (auto& v : *st)
                            if (js::toNumber (v) > 0)
                                r.into = false;
    const int curLen = js::truthy (cur) ? static_cast<int> (js::toNumber (cur, "len")) : 16;
    const int len = r.into ? curLen : r.bars > 0 ? r.bars * 16 : r.chords.size() > 4 ? 64 : 32;
    const auto pattern = [&] (const juce::String& name, int length)
    {
        if (! r.into)
            acts.add (obj ({ { "do", "newPattern" }, { "name", name }, { "length", length } }));
    };
    const auto notesFor = [&] (const juce::String& channel, const juce::Array<juce::var>& notes) { acts.add (obj ({ { "do", "notes" }, { "channel", channel }, { "notes", notes } })); };
    Voices voices { S, rnd, acts, t, style, r.into };
    voices.another = has (t, L"^(add|put|throw|layer|give me|i want|i need)( in| on)? (a|an|another|some)( new| different| other| second)?( \\w+)? (lead|synth|pad|pluck|bass|808)s?( (sound|line))?$");
    const auto drums = [&] (const Beat& b, int length)
    {
        for (auto& [s, st] : b.parts)
            if (! r.without.contains (s))
            {
                const auto ch = voices.of (s);
                acts.add (obj ({ { "do", "steps" }, { "channel", ch }, { "steps", tiled (st, length) } }));
            }
    };
    const auto voiceName = [&] (const juce::String& ch) { return voices.names.isEmpty() ? soundName (model::findSound (ch)) : voices.names[voices.names.size() - 1]; };
    const auto sounds = [&] { return voices.names.isEmpty() ? juce::String() : " Sounds: " + voices.names.joinIntoString (", ") + "."; };
    const auto keyAct = [&] { acts.add (obj ({ { "do", "scale" }, { "key", model::noteNames()[static_cast<size_t> (r.key)] }, { "scale", r.scale } })); };
    const auto finish = [&] (const juce::String& window)
    {
        acts.add (obj ({ { "do", "mode" }, { "value", "pattern" } }));
        acts.add (obj ({ { "do", "open" }, { "window", window } }));
    };
    const auto chordNames = [&]
    {
        juce::StringArray n;
        for (auto& c : r.chords)
            n.add (c.name);
        return "**" + n.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 "))) + "**";
    };
    const juce::String where = r.into ? "in the pattern you have open" : "in a new pattern";
    const int count = (wantBeat ? 1 : 0) + (wantChords ? 1 : 0) + (wantBass ? 1 : 0) + (wantMelody || wantArp ? 1 : 0);

    if (song || whole || count > 1)
    {
        // several parts that belong together: the same key and chords
        const bool all = song || whole;
        const auto b = beatFor (t, rnd, like || mood != nullptr ? style : nullptr);
        const bool hasBeat = (all || wantBeat) && ! noDrums, hasChords = (all || wantChords) && ! noChords, hasBass = (all || wantBass) && ! noBass, hasMelody = (all || wantMelody || wantArp) && ! noMelody;
        if (style == nullptr && hasBeat && ! r.into) // no kind of music named: the beat's
            voices.style = r.style = styleOfTag (b.tag);
        r.bassRhythm = hasBeat || style != nullptr ? b.bass : juce::String();
        if (! has (t, L"\\b(simple|long|slow|sustained|held|ambient|minimal|stabs?|chops?|off.?beat|broken|strummed|picked)\\b"))
            r.chordRhythm = b.chords;
        if (! has (t, L"\\b(simple|slow|calm|sparse|minimal|long|gentle|fast|busy|complex|virtuos\\w*)\\b"))
            r.leadRhythm = b.lead;
        // (an instrument named goes to the part it was named for, else to the melody, or the chords when there is none)
        const auto chordCh = r.chordSound.isNotEmpty() ? r.chordSound : ! hasMelody && r.lead.isNotEmpty() ? r.lead : hasChords ? voices.of ("chords") : juce::String(), leadCh = r.lead.isNotEmpty() ? r.lead : hasMelody ? voices.of ("lead") : juce::String(),
                   bassCh = r.bass.isNotEmpty() ? r.bass : hasBass ? voices.of ("bass") : juce::String();
        if (hasBeat)
        {
            acts.add (obj ({ { "do", "tempo" }, { "bpm", b.bpm } }));
            acts.add (obj ({ { "do", "swing" }, { "amount", b.swing } }));
        }
        const auto mel = [&] { return wantArp ? arpNotes (r, len) : melodyNotes (r, len, rnd); };
        if (! song)
        {
            pattern (hasBeat ? b.name : "Idea in " + r.keyName(), len);
            if (hasBeat)
                drums (b, len);
            if (hasChords)
                notesFor (chordCh, chordNotes (r, len));
            if (hasBass)
                notesFor (bassCh, bassNotes (r, len, rnd));
            if (hasMelody)
                notesFor (leadCh, mel());
            voices.mix (voices.style);
            keyAct();
            finish ("rack");
            juce::StringArray what;
            if (hasBeat)
                what.add ((juce::String ("aAeEiIoO").containsChar (b.tag[0]) || b.tag == "R&B" ? "an " : "a ") + b.tag + " beat at " + juce::String (b.bpm) + " BPM");
            if (hasBass)
                what.add (juce::String ("a bass line") + (r.bass.isNotEmpty() ? " on " + soundName (bassCh) : juce::String()));
            if (hasChords)
                what.add ("the chords " + chordNames());
            if (hasMelody)
                what.add (juce::String (wantArp ? "an arpeggio" : "a melody") + (r.lead.isNotEmpty() ? " on " + soundName (leadCh) : juce::String()));
            juce::String used;
            const auto last = what[what.size() - 1];
            what.remove (what.size() - 1);
            if (like)
            {
                out.say = "Here is an original take with the feel of **" + (like->song.isNotEmpty() ? like->song : like->style.name) + "**: " + (what.isEmpty() ? juce::String() : what.joinIntoString (", ") + " and ") + last + ", in " + r.keyName() + ", " + where
                        + ".\n\nWhat makes that sound: " + like->style.why + "." + sounds() + "\n\nIt's the general style, not a copy of a song. Press Space to hear it, and say \"again\" for another take.";
                return out;
            }
            if (hasBeat)
                used = sounds();
            out.say = "Here is " + (what.isEmpty() ? juce::String() : what.joinIntoString (", ") + " and ") + last + ", all in " + r.keyName() + ", " + where + ". Press Space to hear it. Ask again for another take, or tell me what to change (\"mute the melody\", \"make the pad quieter\").";
            out.say << used;
            return out;
        }
        // a song: a pattern for each part, laid out on the playlist after what is there
        int firstBar = 1;
        if (const auto* clips = js::get (S, "clips").getArray(); clips != nullptr && ! clips->isEmpty())
            firstBar = static_cast<int> (model::songLen (S) / 16) + 1;
        const auto place = [&] (int track, int bar, int bars) { acts.add (obj ({ { "do", "place" }, { "track", track }, { "bar", firstBar + bar }, { "repeat", bars * 16 / len } })); };
        const auto part = [&] (const juce::String& name) { acts.add (obj ({ { "do", "newPattern" }, { "name", name }, { "length", len } })); };
        part ("Song chords");
        notesFor (chordCh, chordNotes (r, len));
        place (1, 0, 32);
        if (hasBeat)
        {
            part ("Song drums");
            drums (b, len);
            place (2, 4, 12);
            place (2, 20, 8);
        }
        if (hasBass)
        {
            part ("Song bass");
            notesFor (bassCh, bassNotes (r, len, rnd));
            place (3, 8, 20);
        }
        if (hasMelody)
        {
            part ("Song melody");
            notesFor (leadCh, mel());
            place (4, 8, 8);
            place (4, 20, 8);
        }
        voices.mix (voices.style);
        keyAct();
        acts.add (obj ({ { "do", "mode" }, { "value", "song" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "list" } }));
        out.say = "A 32-bar " + (like ? "sketch with the feel of **" + (like->song.isNotEmpty() ? like->song : like->style.name) + "** (" + b.tag + ")" : b.tag + " song sketch") + " in " + r.keyName() + " at " + juce::String (b.bpm) + " BPM" + (firstBar > 1 ? ", after what you already have, from bar " + juce::String (firstBar) : juce::String())
                + ": the chords " + chordNames() + " alone, then " + (hasBeat ? "drums, then " : "") + (hasBass && hasMelody ? "bass and melody" : hasBass ? "bass" : hasMelody ? "the melody" : "more chords") + (hasBeat ? ", a break without drums, everything again," : ", a quieter stretch, everything again,") + " and the chords to end. Each part is a pattern of its own, so change one and it changes everywhere.";
        return out;
    }
    if (wantBeat)
    {
        const auto b = beatFor (t, rnd, like || mood != nullptr ? style : nullptr);
        if (! r.into && style == nullptr)
            voices.style = styleOfTag (b.tag);
        pattern (b.name, 16);
        drums (b, r.into ? curLen : 16);
        voices.mix (voices.style);
        if (! r.into) // (the pattern that is open keeps its tempo)
        {
            acts.add (obj ({ { "do", "tempo" }, { "bpm", b.bpm } }));
            acts.add (obj ({ { "do", "swing" }, { "amount", b.swing } }));
        }
        finish ("rack");
        out.say = "Here is a **" + b.name + "** groove (" + b.tag + ")" + (r.into ? juce::String() : " at " + juce::String (b.bpm) + " BPM") + ", " + where + ". Press Space to hear it, then change any step you like." + sounds();
        return out;
    }
    if (wantArp)
    {
        const auto ch = r.sound.isNotEmpty() ? r.sound : voices.of ("lead");
        pattern ("Arp " + model::noteNames()[static_cast<size_t> (r.key)], len);
        notesFor (ch, arpNotes (r, len));
        voices.mix (style);
        keyAct();
        finish ("roll");
        out.say = "An arpeggio over " + chordNames() + " on " + voiceName (ch) + ", " + where + ". Press Space to hear it.";
        return out;
    }
    if (wantChords)
    {
        const auto ch = r.sound.isNotEmpty() ? r.sound : voices.of ("chords");
        pattern ("Chords " + r.chords.front().name, len);
        notesFor (ch, chordNotes (r, len));
        voices.mix (style);
        if (! byName)
            keyAct();
        finish ("roll");
        out.say = (byName ? juce::String ("The chords ") : "A progression in " + r.keyName() + ": ") + chordNames() + ", over " + juce::String (len / 16) + (len > 16 ? " bars on " : " bar on ") + voiceName (ch) + ", " + where
                + ". Press Space to hear it, then drag notes in the piano roll to try variations.";
        return out;
    }
    if (wantBass)
    {
        if (style != nullptr)
            r.bassRhythm = beatFor (t, rnd, like || mood != nullptr ? style : nullptr).bass;
        const auto ch = r.sound.isNotEmpty() ? r.sound : voices.of ("bass");
        pattern ("Bass " + model::noteNames()[static_cast<size_t> (r.key)], len);
        notesFor (ch, bassNotes (r, len, rnd));
        voices.mix (style);
        finish ("roll");
        out.say = "A bass line in " + r.keyName() + ", under the chords " + chordNames() + ", " + where + ". Press Space to hear it. Try \"a simple bass line\" or \"a rolling bass line\" for another feel.";
        return out;
    }
    const auto ch = r.sound.isNotEmpty() ? r.sound : voices.of ("lead");
    const int mlen = r.into ? curLen : r.bars > 0 ? r.bars * 16 : 32;
    pattern ("Melody idea", mlen);
    notesFor (ch, melodyNotes (r, mlen, rnd));
    voices.mix (style);
    keyAct();
    finish ("roll");
    out.say = "A short melody in " + r.keyName() + " on " + voiceName (ch) + ", " + where + ". It's random within the scale, so ask again for another take, then keep the bits you like.";
    return out;
}

std::optional<LocalReply> tour (const juce::String& text)
{
    const std::wstring w (text.toLowerCase().toWideCharPointer());
    for (auto& n : nav())
        if (std::regex_search (w, n.re))
            return LocalReply { n.say, { obj ({ { "do", "guide" }, { "steps", n.steps } }) } };
    return std::nullopt;
}

// "what tempo is house?"
std::optional<LocalReply> usualTempo (const juce::String& t)
{
    if (! has (t, L"\\b(tempo|bpm|how fast)\\b") || ! isQuestion (t))
        return std::nullopt;
    for (auto& g : genres())
        if (has (t, g.re))
        {
            juce::Random any (1);
            const auto b = beatFor (t, any);
            return LocalReply { juce::String (b.tag.substring (0, 1).toUpperCase() + b.tag.substring (1)) + " usually sits around " + juce::String (b.bpm) + " BPM. Say \"tempo " + juce::String (b.bpm) + "\" to set it, or \"make a " + b.tag
                                    + " beat\" to start from one.", {} };
        }
    return std::nullopt;
}

// everything the helper can do with a message, or nothing
struct Talk
{
    std::vector<juce::String> about; // the channels the last message was about: "it"
    juce::String text;               // what it asked for: "again", "the same for the bass"
    struct Change
    {
        juce::String act, channel, name, field; // the action's word, and where the project keeps it
        double before, after;
    };
    std::vector<Change> changes; // knobs it turned: "a bit more", "too much"
    std::vector<juce::String> tried; // sounds it put on a channel
    juce::String last;           // what it said it did
    juce::String offer;          // what an answer suggested: "yes, do it"
    std::optional<words::Targets> instead;
    std::vector<juce::String> group; // the channels it added, one after the other: "them"
    bool fresh = true;               // this message hasn't added one yet
};
Talk& talk()
{
    static Talk t; // (message thread only)
    return t;
}

Writer writerFor (juce::Random& rnd)
{
    return { rnd,
             [&rnd] (const juce::String& kind, const juce::String& words, const juce::var& S, int steps)
             {
                 const auto like = exampleIn (words);
                 const auto* style = like ? &like->style : styleNamed (words.toLowerCase());
                 auto r = read (like ? like->rest : words, S, rnd, style);
                 if (style != nullptr)
                     r.bassRhythm = beatFor (words.toLowerCase(), rnd, like ? style : nullptr).bass;
                 return kind == "chords" ? chordNotes (r, steps) : kind == "bass" ? bassNotes (r, steps, rnd) : kind == "arp" ? arpNotes (r, steps) : melodyNotes (r, steps, rnd);
             },
             talk().tried,
             [&rnd] (const juce::String& words) -> std::optional<Groove>
             {
                 const auto t = words.toLowerCase();
                 if (t.isNotEmpty() && std::none_of (genres().begin(), genres().end(), [&t] (auto& g) { return has (t, g.re); }))
                     return std::nullopt;
                 const auto b = beatFor (t.isEmpty() ? pick (genres(), rnd).beat.tag : t, rnd);
                 return Groove { b.name, b.tag, b.bpm, b.swing, b.parts };
             } };
}

std::optional<LocalReply> understand (const juce::String& text, const juce::var& S, juce::Random& rnd, bool loose)
{
    if (auto a = usualTempo (text.toLowerCase()))
        return a;
    if (auto a = answerFor (text, S))
        return a;
    if (isQuestion (text))
        return tour (text);
    // a key named once is for every part: "drums, bass and a melody in F minor"
    juce::String key;
    {
        std::wsmatch m;
        const std::wstring w (text.toWideCharPointer());
        if (std::regex_search (w, m, std::wregex (L"\\bin (?:the key of )?([a-gA-G](?:#|b| sharp| flat)? ?(?:minor|major|min|maj|dorian|phrygian|lydian|mixolydian))\\b")))
            key = juce::String (m.str (1).c_str());
    }
    const auto maker = [&] (const juce::String& part, const juce::var& now) { return make (key.isNotEmpty() && ! part.containsIgnoreCase (key) ? part + " in " + key : part, now, rnd, false); };
    const auto writer = writerFor (rnd);
    // several parts asked for in one go ("a beat with chords and a bass line", "chords Am, F, C, G"): one piece
    const auto t = words::replaced (text.toLowerCase(), L"\\b(every|each|on|other|first|last|off|down|the \\w+) beats?\\b", L" ");
    const int parts = (has (t, beatWord) ? 1 : 0) + (has (t, chordWord) ? 1 : 0) + (has (t, L"\\bbass ?lines?\\b|\\b(with|and|a|an|some|,) ?(\\w+ )?bass\\b") ? 1 : 0) + (has (t, melodyWord) ? 1 : 0);
    const bool other = talk().instead || has (t, L"\\b(change|remove|delete|replace|arrange|make (it|the|that|this)|switch|put (it|this|that))\\b.*\\b(and|then)\\b|\\b(and|then)\\b.*\\b(change|remove|delete|replace|arrange|make (it|the|that|this)|put (it|this|that)|switch)\\b|^(change|copy|remove|delete|clear|arrange|switch|swap|replace|fix|redo|vary)\\b|^(make|let|have) (the|my|it|this|that)\\b|"
                                 L"\\b(add|turn|mute|solo|pan|tempo|key|open|play|then|called|swap|tune|set)\\b.*\\b(and|then)\\b|\\b(and|then)\\b.*\\b(add|turn|mute|solo|pan|set|open|play|swap|tune|make|tempo)\\b");
    // ("add 4 percussion sounds and make a rhythm with them" is no new beat)
    const bool forThem = has (t, L"\\b(for|with|using|on|from) (them|these|those|each)\\b");
    if (! forThem && ((parts > 1 || (parts == 1 && has (t, beatWord) && has (t, writeVerb) && has (t, L"\\b(with|without|no|at \\d+)\\b"))) && ! other) || ! chordsNamed (text, Request()).empty())
        if (auto c = commandFor (text, S, { maker, writer, talk().about, {}, true, &talk().group, &talk().fresh }))
            return c;
    if (auto c = commandFor (text, S, { maker, writer, talk().about, talk().instead, false, &talk().group, &talk().fresh }))
        return c;
    return loose ? make (text, S, rnd, true) : std::nullopt;
}

// what a style is made of, in words
juce::String about (const Style& s, const juce::String& song)
{
    juce::StringArray some;
    for (auto* role : { "kick", "bass", "chords", "lead" })
        if (const auto ids = s.soundsFor (role); ! ids.isEmpty())
            some.add (soundName (ids[0]));
    const auto name = song.isNotEmpty() ? song : s.name;
    const auto genre = s.kind.isNotEmpty() ? (s.kind.equalsIgnoreCase (s.name) ? s.genre : s.kind) : s.genre;
    juce::String t;
    t << "**" << name << "**" << (song.isNotEmpty() ? " (in the style of " + s.name + ")" : juce::String()) << ": " << s.why.trimCharactersAtEnd (".") << ".\n\n";
    if (genre.isNotEmpty())
        t << (s.kind.isNotEmpty() && ! s.kind.equalsIgnoreCase (s.name) ? "That's " : "It builds on ") << genre << ", ";
    if (s.lo > 0)
        t << (genre.isEmpty() ? "It's " : "") << "at " << (s.hi > s.lo ? juce::String (s.lo) + " to " + juce::String (s.hi) : "about " + juce::String (s.lo)) << " BPM";
    if (s.key >= 0)
        t << " in " << model::noteNames()[static_cast<size_t> (s.key)] << " " << s.scale;
    else if (s.scale.isNotEmpty())
        t << (s.lo > 0 ? ", mostly in " : genre.isEmpty() ? "It's mostly in " : "mostly in ") << s.scale;
    t << ".\n\nSounds that fit: " << some.joinIntoString (", ") << ".";
    return t;
}

// "make it sound like X", "a lead like X", "how does X make beats?", "an X type beat"
std::optional<LocalReply> likeThat (const juce::String& text, const Example& ex, const juce::var& S, juce::Random& rnd)
{
    const auto t = text.toLowerCase(), rest = ex.rest.toLowerCase();
    const auto& style = ex.style;
    const auto name = ex.song.isNotEmpty() ? ex.song : style.name;
    const auto say = "Say \"make a beat like " + name + "\" for one with that feel.";
    // ("what this track is missing is a trumpet, as in those mariachi songs" asks for a trumpet)
    if (! text.endsWithChar ('?') && has (t, L"^what (this|the|my|our|i|we|it)\\b.*\\b(is missing|needs|want|need|would like|am after|are after|'?m after)\\b"))
        return std::nullopt;
    if ((isQuestion (text) || has (t, L"^(who|what|how|why|which|when|tell me about|explain|describe)\\b")) && ! has (t, L"^(can|could|would|will) (you|u|we)\\b|^how about\\b|^what if\\b"))
        return LocalReply { about (style, ex.song) + "\n\n" + say, {} };
    LocalReply out;
    auto& acts = out.actions;
    static const std::vector<std::pair<const wchar_t*, const char*>> parts { { L"\\b(drums?|drum ?kit|kit|percussion|groove)\\b", "drums" }, { L"\\bkicks?\\b", "kick" }, { L"\\bsnares?\\b", "snare" }, { L"\\bclaps?\\b", "clap" }, { L"\\bopen ?hats?\\b", "openhat" }, { L"\\b(hi.?)?hats?\\b", "hat" },
                                                                             { L"\\b(bass(?! house)|808s?|sub)\\b", "bass" }, { L"\\b(chords?|pads?|keys|piano)\\b", "chords" }, { L"\\b(leads?|melod(y|ies)|synths?|hooks?|bells?|plucks?)\\b", "lead" } };
    juce::String part;
    const auto plain = rest.replace ("drum and bass", " ");
    for (auto& [re, role] : parts)
        if (part.isEmpty() && has (plain, re))
            part = role;
    const bool change = has (t, L"^(make|turn|change|get|have|give|switch|convert|swap|flip|transform|remix|i want|i need|can|could|let|it|the|this|my)\\b") && has (rest, L"\\b(it|this|that|the|my|everything|whole)\\b (whole |entire |current )?(\\w+ )?(\\w+ )?(more |sound|feel|to be|into|be|like|a bit|a little|closer|to |in )");
    const bool another = has (t, L"^(make|create|write|give|do|produce|build|cook up|recreate|remake|start|compose) (me |us )?(something|anything|an?(?! (bit|little|lot|touch)\\b)|some|another|the (vibe|feel|sound|style))\\b") || has (t, L"\\b(another|new|something|a|an|some|one)\\b( \\w+)? (like|by|from|similar|inspired|in the)\\b") && ! has (t, L"^(change|swap|switch|replace|turn)\\b");
    const auto cur = model::curPat (S);
    Voices v { S, rnd, acts, t, &style, false };
    juce::StringArray there;
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            there.add (js::get (c, "type").toString());
    juce::StringArray now;
    // a role's channels: those in the open pattern, else all of them
    const auto playing = [&] (const juce::String& role)
    {
        std::vector<juce::var> here, all;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (roleOfChannel (c) == role)
                {
                    all.push_back (c);
                    if (playsIn (c, cur))
                        here.push_back (c);
                }
        return here.empty() ? all : here;
    };
    const auto swap = [&] (const juce::String& role)
    {
        const auto list = playing (role);
        if (list.empty())
            return false;
        const auto& c = list.front();
        const auto id = js::get (c, "id").toString(), sound = soundLike (style, role, t, there, rnd);
        acts.add (obj ({ { "do", "sound" }, { "channel", id }, { "sound", sound } }));
        auto a = obj ({ { "do", "mix" }, { "channel", id } });
        if (Voices::touches (&style, role, a))
            acts.add (a);
        now.add (soundName (sound));
        return true;
    };
    const auto rhythm = [&]
    {
        // the style's drums, on the channels there are
        const auto b = beatFor (t, rnd, &style);
        const int len = std::max (16, static_cast<int> (js::toNumber (cur, "len")));
        juce::StringArray kept;
        for (auto& [role, st] : b.parts)
        {
            const auto steps = tiled (st, len);
            juce::String ch;
            for (auto& c : playing (roleKind (role)))
                if (ch.isEmpty() && ! kept.contains (js::get (c, "id").toString()))
                {
                    ch = js::get (c, "id").toString();
                    const auto sound = soundLike (style, role, t, there, rnd);
                    acts.add (obj ({ { "do", "sound" }, { "channel", ch }, { "sound", sound } }));
                    now.add (soundName (sound));
                }
            if (ch.isEmpty())
            {
                ch = v.of (role);
                now.add (v.names[v.names.size() - 1]);
            }
            kept.add (ch);
            acts.add (obj ({ { "do", "steps" }, { "channel", ch }, { "steps", steps } }));
        }
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (juce::StringArray { "kick", "snare", "clap", "hat", "openhat", "rim", "shaker", "crash", "tom" }.contains (roleOfChannel (c)) && ! kept.contains (js::get (c, "id").toString()) && playsIn (c, cur))
                    acts.add (obj ({ { "do", "clear" }, { "channel", js::get (c, "id") } }));
        return b;
    };
    const auto undo = [] { return juce::String (" Say \"undo\" if it isn't what you meant."); };
    if (change && part.isNotEmpty() && ! another)
    {
        if (part == "drums")
            rhythm();
        else if (! swap (part))
            acts.add (obj ({ { "do", "addChannel" }, { "sound", soundLike (style, part, t, there, rnd) } }));
        v.mix (&style);
        out.say = "The " + (part == "openhat" ? juce::String ("open hat") : part) + (part == "drums" || part == "chords" ? " are" : " is") + " closer to **" + name + "** now" + (now.isEmpty() ? juce::String() : ": " + now.joinIntoString (", ")) + ". Say \"again\" for another." + undo();
        return out;
    }
    if (change && ! another)
    {
        juce::Array<juce::var> pats;
        const auto b = rhythm();
        for (auto* role : { "bass", "chords", "lead" })
            swap (role);
        v.mix (&style);
        const double bpm = js::toNumber (S, "bpm"), speed = bpm >= style.lo && bpm <= style.hi ? bpm : b.bpm;
        acts.add (obj ({ { "do", "tempo" }, { "bpm", speed } }));
        acts.add (obj ({ { "do", "swing" }, { "amount", b.swing } }));
        out.say = "Your notes are the same, with the feel of **" + name + "** around them: " + style.genre + " drums at " + juce::String (speed) + " BPM and other sounds (" + now.joinIntoString (", ") + ").\n\nWhat makes that sound: " + style.why + "." + undo();
        return out;
    }
    // "add an 808 like X", "give me a lead like X": one sound (notes when notes are asked for)
    if (part.isNotEmpty() && part != "drums" && ! has (rest, L"\\b(more|less|reverb|delay|echo|drive|louder|quieter|brighter|darker|chords?|progressions?|melod(y|ies)|bass ?lines?|hooks?|riffs?|beats?|with|and)\\b"))
    {
        const auto sound = soundLike (style, part, t, there, rnd);
        acts.add (obj ({ { "do", "addChannel" }, { "sound", sound } }));
        auto a = obj ({ { "do", "mix" }, { "channel", sound } });
        if (Voices::touches (&style, part, a))
            acts.add (a);
        out.say = "Added " + soundName (sound) + ", a sound that fits **" + name + "**. Say \"again\" for another one, or \"write a " + (part == "bass" ? "bass line" : "melody") + " on " + soundName (sound).toLowerCase() + "\".";
        return out;
    }
    // (just the name, "I love X": that's no request for music)
    if (has (t, L"^(i |we |my |he |she |they |do you |did you |have you )") && ! has (t, L"^(i|we) (want|need|wanna|would like|'?d like|would love)\\b"))
        return std::nullopt;
    for (bool loose : { false, true })
        if (auto r = make (text, S, rnd, loose))
            return r;
    return std::nullopt;
}

// The sentence as a whole, when it isn't one of the short commands the phrases below know.
std::optional<LocalReply> meant (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    const auto m = meaningOf (q, S);
    if (! m.any())
        return std::nullopt;
    LocalReply out;
    if (! m.commands.isEmpty())
    {
        const auto maker = [&] (const juce::String& part, const juce::var& now) { return make (part, now, rnd, false); };
        const auto writer = writerFor (rnd);
        if (auto r = commandFor (m.commands.joinIntoString ("; "), S, { maker, writer, talk().about, {}, false, &talk().group, &talk().fresh }))
            out = *r;
        if (out.actions.isEmpty() && m.direct.say.isEmpty())
            return std::nullopt;
    }
    out.actions.addArray (m.direct.actions);
    out.say = out.say.isEmpty() ? m.direct.say : m.direct.say.isEmpty() ? out.say : out.say + " " + m.direct.say;
    return out;
}

LocalReply localCore (const juce::String& said, const juce::var& S, juce::Random& rnd);

// Commands or requests one after the other, on a copy as it goes, so each sees what the ones before it did
LocalReply carry (const juce::StringArray& commands, const juce::var& S, juce::Random& rnd, juce::StringArray& missed, juce::StringArray& said, const std::vector<bool>* asked = nullptr)
{
    model::ProjectState copy;
    copy.setProject (js::deepCopy (S));
    LocalReply out;
    std::vector<std::pair<juce::String, juce::String>> renamed; // ("change the lead to a piano, move it up": it has another name now)
    const auto names = [&copy]
    {
        std::map<juce::String, juce::String> m;
        if (const auto* chans = js::get (copy.project(), "channels").getArray())
            for (auto& ch : *chans)
                m[js::get (ch, "id").toString()] = js::get (ch, "name").toString();
        return m;
    };
    for (int n = 0; n < commands.size(); ++n)
    {
        auto c = commands[n];
        for (auto& [was, is] : renamed)
            if (const int at = c.toLowerCase().indexOf ("the " + was.toLowerCase()); at >= 0 && ! juce::CharacterFunctions::isLetter (c[at + 4 + was.length()]))
                c = c.replaceSection (at + 4, was.length(), is);
        const auto before = names();
        auto r = localCore (c, copy.project(), rnd);
        // (talk around the requests may say what is wrong, but it doesn't make or remove anything)
        if (asked != nullptr && ! (*asked)[static_cast<size_t> (n)])
            if (r.actions.isEmpty() || std::any_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return ! juce::StringArray { "mix", "tempo", "swing", "key" }.contains (js::get (a, "do").toString()); }))
                continue;
        if (r.actions.isEmpty() || std::all_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return js::get (a, "do").toString() == "guide"; }))
        {
            missed.add (c);
            continue;
        }
        Hooks none;
        const auto did = run (copy, r.actions, none);
        for (auto& [i, id] : did.made) // (the same ids when it is done for real)
            js::set (r.actions[i], "as", id);
        for (auto& [id, name] : names())
            if (const auto it = before.find (id); it != before.end() && it->second != name)
                renamed.emplace_back (it->second, name);
        // "make them quieter", next: what was added just now
        std::vector<juce::String> added;
        for (auto& [i, id] : did.made)
            if (js::get (r.actions[i], "do").toString() == "addChannel")
                added.push_back (id);
        if (! added.empty())
        {
            auto& g = talk().group;
            if (std::none_of (added.begin(), added.end(), [&g] (auto& id) { return std::find (g.begin(), g.end(), id) != g.end(); }))
                g = added;
            talk().about = g;
        }
        out.actions.addArray (r.actions);
        said.addIfNotAlreadyThere (r.say);
    }
    // one window at the end is enough
    for (int i = out.actions.size() - 1, seen = 0; i >= 0; --i)
        if (js::get (out.actions[i], "do").toString() == "open" && seen++ > 0)
            out.actions.remove (i);
    return out;
}

// A long message that asks for several things: each on its own, so none is lost among the others
std::optional<LocalReply> oneByOne (const juce::String& message, const juce::var& S, juce::Random& rnd)
{
    static bool inside = false; // (message thread only)
    if (inside || wantsToKnow (message))
        return std::nullopt;
    auto requests = requestsIn (message, S);
    if (requests.list.empty())
        requests = requestsIn (plainer (respelled (message, S)), S); // ("trun up the kick, turn down the hats")
    if (requests.list.empty())
        return std::nullopt;
    const auto was = talk();
    const juce::ScopedValueSetter<bool> in (inside, true);
    juce::StringArray missed, said, all;
    std::vector<bool> asked;
    for (auto& r : requests.list)
    {
        all.add (r.text);
        asked.push_back (r.asked);
    }
    auto out = carry (all, S, rnd, missed, said, &asked);
    const auto wanted = std::count (asked.begin(), asked.end(), true);
    if (out.actions.isEmpty() || (missed.size() > 0 && missed.size() * 2 >= wanted)) // (not a list after all: the sentence as a whole)
    {
        talk() = was;
        return std::nullopt;
    }
    if (requests.alone.isNotEmpty())
    {
        const auto keep = words::targetsIn (requests.alone, S);
        juce::StringArray kept;
        for (auto& c : keep.list)
        {
            const auto id = js::get (c, "id").toString();
            if (out.actions.removeIf ([&id] (const juce::var& a) { return js::get (a, "channel").toString() == id && ! juce::StringArray { "steps", "notes" }.contains (js::get (a, "do").toString()); }) > 0)
                kept.add (js::get (c, "name").toString());
        }
        if (out.actions.isEmpty())
        {
            talk() = was;
            return std::nullopt;
        }
        if (! kept.isEmpty())
            said.add ("The " + kept.joinIntoString (" and the ") + (kept.size() > 1 ? " are" : " is") + " as before.");
    }
    if (said.size() < 3)
        out.say = said.joinIntoString (" ");
    else // what was done, without the tips after each
        for (auto& s : said)
        {
            const auto first = s.upToFirstOccurrenceOf ("\n", false, false).upToFirstOccurrenceOf (". ", false, false);
            out.say << (out.say.isEmpty() ? "" : "\n") << juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2 ")) << first << (first.endsWithChar ('.') ? "" : ".");
        }
    if (! missed.isEmpty())
        out.say << (said.size() < 3 ? " " : "\n") << "I didn't get this part: \"" << missed.joinIntoString ("\", \"") << "\".";
    return out;
}

// About kinds of music and artists: what they are, what makes them sound that way; and names it doesn't know
std::optional<LocalReply> aboutMusic (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    static juce::String waiting; // the name it didn't know, just asked about (message thread only)
    const auto was = std::exchange (waiting, {});
    const auto text = cleaned (q), t = text.toLowerCase();
    // "it's like rage", "drill": the answer
    if (was.isNotEmpty() && juce::StringArray::fromTokens (t, " ", "").size() <= 7)
    {
        const auto kind = juce::String (std::regex_replace (std::wstring (text.toWideCharPointer()), std::wregex (L"^(?:it'?s|he'?s|she'?s|they'?re|its|it is|they are|that'?s|kind of|kinda|sort of|more|like|just|basically|a|an|some|similar to|close to|probably|maybe|make|i think|um|uh|,| )+\\b|\\b(?:type|beats?|music|rapper|artist|producer|stuff|please|style)\\b|[.!?]", std::regex::icase), std::wstring()).c_str()).trim();
        if (kind.isNotEmpty() && (namesGenre (kind.toLowerCase()) || musicCalled (kind, false)))
            if (auto r = make ("make a " + kind + " type beat", S, rnd, false))
            {
                if (! has (t, writeVerb)) // (else a request of its own)
                    r->say = "Got it: " + kind + ", for " + was + ". " + r->say;
                return r;
            }
    }
    auto ex = exampleIn (text);
    if (! ex)
        ex = exampleIn (q); // ("Lil Baby": "lil" is part of the name)
    const bool asks = has (t, L"^(so |ok(ay)? |hey |yo |and )*(what('?s| is| are| makes?| gives?| does| kind| do)|who('?s| is| are)|why (do|does|is|are)|how come|describe|tell me (about|what)|explain|define|how (do|does|did|is|are) (?!(i|you|we|u)\\b))");
    if (asks && ! ex && has (t, L"\\b(what (makes|gives)|why (do|does|is|are)|how (do|does|is|are))\\b") && has (t, L"\\b(beats?|music|songs?|tracks?|drums?|producers?)\\b") && ! has (t, L"\\b(my|this|the|it|that)\\b"))
        if (const auto* g = styleNamed (t); g != nullptr)
            return LocalReply { about (*g, {}) + "\n\nSay \"make a " + g->name.toLowerCase().replace ("r&b", "R&B").replace ("uk ", "UK ") + " beat\" to hear one.", {} };
    if (ex)
        return std::nullopt; // (it goes on from there)
    // "what is jersey club?" (a main genre)
    if (has (t, L"^(so |ok(ay)? |hey |yo |and )*(what('?s| is| are)|describe|explain|define|tell me (more )?about)\\b") && ! has (t, L"\\b(my|this|the|it|that|you|your)\\b"))
        if (const auto m = musicNamed (text); m && ! m->artist && ! m->guessed && explanations (m->name).isEmpty() && text.substring (m->start + m->length).trim().length() < 8)
            return LocalReply { about (m->style, {}) + "\n\nSay \"make a " + inSentence (m->name) + " beat\" to hear one.", {} };
    // "how do I make my drums bounce?"
    if (has (t, L"^(how (do|can|would|should) (i|we|you)|how to|what makes|why (do|does|is|are|don'?t|doesn'?t|isn'?t|aren'?t)|help me)\\b.*\\b(bounc(e|y|ier)|groov(e|y)|swing|less (stiff|robotic)|feel (alive|human|good))\\b") && ! has (t, L"\\b(to|as|into) (an? )?(mp3|wav|file|audio)|\\bbounce (it|this|the|my|a) ?(song|track|project|mix|loop|down|out|to)?\\b"))
        return LocalReply { "Bounce comes from what happens between the beats:\n- **Swing:** delay every second step a little (try \"more swing\").\n- **Kicks off the beat:** move one or two kicks to just before or after a beat.\n- **Loud and quiet:** make the hats between the beats quieter, and add soft ghost snares.\n- **Holes:** take a few hits out, so the others land harder.\n\nSay \"make the drums bouncier\" and I'll start.", {} };
    // a name it doesn't know: no guessing
    const auto name = unknownName (q);
    if (name.isEmpty() || asks)
    {
        if (asks && has (t, L"^(who|what makes|how does|why does)\\b") && has (t, L"\\b(beats?|drums?|music|sound|808s?|songs?|producer|rapper|artist)\\b") && ! has (t, L"\\b(my|i|this|it|the|a|an|you|beatbench)\\b") && ! namesGenre (t))
            return LocalReply { "I don't know that artist, so I'd only be guessing. Tell me what kind of music it is and I can say what makes that sound, or drop one of their songs on this panel and I'll work it out by listening.", {} };
        return std::nullopt;
    }
    // (words of its own trade: "a kick type beat", "a reverb song")
    if (ordinary (name) || namesGenre (name.toLowerCase()))
        return std::nullopt;
    waiting = name;
    return LocalReply { "I don't know **" + name + "** yet, and I don't want to guess and give you the wrong sound. Tell me what it's like (\"rage\", \"like Travis Scott\", \"sad piano trap\") and I'll make that. "
                        "Or drop one of their songs on this panel: I'll listen to it and make something new with that feel.", {} };
}

LocalReply localCore (const juce::String& message, const juce::var& S, juce::Random& rnd)
{
    if (auto r = aboutMusic (message, S, rnd))
        return *r;
    const auto said = plainer (message);
    if (auto r = oneByOne (said, S, rnd))
        return *r;
    for (auto& t : { cleaned (said).toLowerCase(), said.toLowerCase().trim() })
        if (auto r = noteRequest (t, S))
            return *r;
    auto q = withoutNicknames (said, S);
    auto text = cleaned (q);
    if (const auto two = withPatternLast (text); two != text) // ("a pattern with 5 snares": add them, then the pattern)
        q = text = two;
    for (auto& t : { text, said, plainer (respelled (said, S)) })
        if (auto r = listOfSounds (t, S, rnd))
        {
            // (tried out on a copy, for the ids they'll have: "write a melody for them" comes next)
            model::ProjectState copy;
            copy.setProject (js::deepCopy (S));
            Hooks none;
            talk().group.clear();
            for (auto& [i, id] : run (copy, r->actions, none).made)
            {
                js::set (r->actions[i], "as", id);
                talk().group.push_back (id);
            }
            talk().about = talk().group;
            return *r;
        }
    auto ex = exampleIn (text);
    if (! ex)
        ex = exampleIn (q);
    if (ex)
    {
        if (auto r = likeThat (exampleIn (text) ? text : q, *ex, S, rnd))
            return *r;
        const auto r = localCore (ex->rest, S, rnd); // ("more reverb, like X")
        const auto name = ex->song.isNotEmpty() ? ex->song : ex->style.name;
        return ! r.actions.isEmpty() ? r : LocalReply { about (ex->style, ex->song) + "\n\nSay \"make a beat like " + name + "\" for one with that feel, or \"make it sound like " + name + "\" to change what you have.", {} };
    }
    const auto again = respelled (text, S); // (misspelt, perhaps)
    const auto style = [] (const juce::String& t)
    {
        const auto l = t.toLowerCase();
        return std::any_of (genres().begin(), genres().end(), [&l] (auto& g) { return has (l, g.re); });
    };
    if (again != text && style (again) && ! style (text)) // "a tecno beat" is a beat either way, but of which kind?
        if (auto r = understand (again, S, rnd, true))
            return *r;
    const int length = juce::StringArray::fromTokens (said.trim(), " ", "").size();
    // (a long sentence that only mentions drums or a song doesn't ask for new ones; a question changes nothing)
    const bool asks = wantsToKnow (q), makes = asksToMake (q);
    const auto fine = [&] (const LocalReply& r)
    {
        const auto any = [&r] (const juce::StringArray& what) { return std::any_of (r.actions.begin(), r.actions.end(), [&what] (auto& a) { return what.contains (js::get (a, "do").toString()); }); };
        if (asks && ! r.actions.isEmpty() && ! std::all_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return juce::StringArray { "guide", "open", "lesson", "play", "stop", "undo", "redo", "hear", "plugins" }.contains (js::get (a, "do").toString()); }))
            return false;
        return length < 7 || makes || ! any ({ "newPattern" });
    };
    // a short, direct command ("mute the kick") is for the phrases first; anything longer is looked at as a whole
    // ("mute the hats, solo the lead and set the tempo to 90" is three short ones)
    const auto low = q.toLowerCase();
    const auto pieces = juce::StringArray::fromTokens (words::replaced (low, L"\\s*(,|;|\\band\\b|\\bthen\\b)+\\s*", L"\n"), "\n", "").size();
    const bool direct = has (low, L"^(please |can you |could you |now )?(add|make|turn|set|mute|unmute|solo|pan|put|change|swap|replace|remove|delete|clear|write|create|give|raise|lower|boost|cut|tune|move|copy|start|build|arrange|shift|loop|double|play|sidechain|harmoni[sz]e|layer|transpose|end|drop|more|less|speed|slow|only use|sync|quantize|lead on)\\b") && ! has (low, L"^start with (only|just)\\b.*\\b(joins?|later|comes? in|enters?)\\b|\\b(it'?s|its too|that way|so (that|it|the)|because|since|while|instead|like (it|they)|i'?d|i want|should)\\b|[.!?] ") && length <= pieces * 8;
    // (what is wrong, how it feels: that's for the whole sentence)
    // ("jazzy chords in D minor", "let's hear it with a piano")
    const bool plain = has (low, L"^\\w+( \\w+)? on (every|the|\\d)") || (length < 9 && (has (low, L"^(an? |some )?(?!how |what |i |this |that |more |less |the |my )([\\w-]+ ){0,5}(chords?|progression|melody|bass ?line|loop|song|track|drums|beat)( (in|at|with|for|like) .*)?$") || has (low, L"\\bhear (it|this) (with|on|as)\\b")));
    if ((direct || plain || (length <= 4 && ! has (low, L"\\bas\\b"))) && ! asks)
        for (auto& t : { text, again })
            if (auto r = understand (t, S, rnd, false); r && ! r->actions.isEmpty() && fine (*r))
            {
                const auto does = [&r] (const char* what) { return std::any_of (r->actions.begin(), r->actions.end(), [what] (auto& a) { return js::get (a, "do").toString() == what; }); };
                // (a new beat because of one word, or a tour because of another: only if it means nothing else)
                if (does ("guide") || r->say.contains ("I didn't get this part") || r->say.contains ("I'm not sure what to take out") || (does ("newPattern") && ! has (low, L"\\b(make|write|create|give|generate|build|cook|start|do|produce|program|another|new|beat|random|surprise)\\b") && ! plain))
                    if (auto m = meant (q, S, rnd))
                        return *m;
                return *r;
            }
    for (auto& t : { q, again })
        if (auto r = meant (t, S, rnd))
            return *r;
    // (one word it knows in a long sentence is no reason to change something: better to say so)
    const bool guess = length > 11 && ! direct && ! asks && ! has (low, L"\\b(make|write|create|generate|give me|add|compose|build|cook|produce|come up with|start me)\\b.*\\b(beat|songs?|chords?|progression|melod(y|ies)|hook|riff|bass ?line|808|track|drums?|loop|groove|arp|fill|pattern)\\b") && ! has (low, L"\\b\\w+ (type beat|vibes?)\\b");
    for (bool loose : { false, true })
        for (auto& t : { text, again })
            if (auto r = understand (t, S, rnd, loose); r && fine (*r) && (! guess || r->actions.isEmpty()))
                return *r;
    // (a tour is for who asks where or how, not for any sentence with "notes" in it)
    if (length <= 4 || asks || isQuestion (text) || has (low, L"\\b(where|how|show me|find|open|window|help)\\b"))
        for (auto& t : { text, again })
            if (auto r = tour (t))
                return *r;
    if (auto r = suggestionsFor (again, S))
        return *r;
    return { juce::String (juce::CharPointer_UTF8 ("I didn't understand that one. I'm the built-in helper: I know a lot of phrases, but I'm not an AI model (you can connect one in Settings, Assistant). "
                                                   "Say \xe2\x80\x9chelp\xe2\x80\x9d for everything I can do, or try \xe2\x80\x9cmake a drill beat\xe2\x80\x9d, \xe2\x80\x9c" "add a real violin\xe2\x80\x9d, "
                                                   "\xe2\x80\x9cthe bass is too loud\xe2\x80\x9d, \xe2\x80\x9csnare on 2 and 4\xe2\x80\x9d or \xe2\x80\x9cwhere is the mixer?\xe2\x80\x9d")),
             {} };
}
// what kind of free plug-in a sentence is about ("a free reverb"), or empty
juce::String pluginKindIn (const juce::String& t)
{
    static const std::pair<const wchar_t*, const char*> kinds[] {
        { L"\\breverbs?\\b", "reverb" }, { L"\\b(delays?|echo(es)?)\\b", "delay" }, { L"\\b(eqs?|equali[sz]ers?)\\b", "eq" }, { L"\\bcompressors?\\b", "compressor" }, { L"\\b(limiters?|clippers?|maximi[sz]ers?)\\b", "limiter" },
        { L"\\b(distortions?|saturators?|saturation|overdrives?)\\b", "distortion" }, { L"\\b(auto.?tune|pitch|tuning)\\b", "pitch" }, { L"\\b(chorus(es)?|flangers?|phasers?)\\b", "modulation" }, { L"\\bfilters?\\b", "filter" },
        { L"\\b(synths?|synthesi[sz]ers?|serum)\\b", "synth" }, { L"\\bsamplers?\\b", "sampler" }, { L"\\b(guitars?|amps?)\\b", "guitar" }, { L"\\b(pianos?|keys|keyboards?|organs?)\\b", "keys" }, { L"\\b(drums?|drum machines?|drum kits?)\\b", "drums" },
        { L"\\b(808s?|bass(es)?)\\b", "bass" }, { L"\\b(strings|orchestras?|violins?|brass)\\b", "orchestral" }, { L"\\b(tape|vinyl|lo.?fi|bit.?crush(ers?|ing)?)\\b", "lofi" }, { L"\\b(vocoders?|de.?essers?)\\b", "vocal" },
        { L"\\b(meters?|loudness|analy[sz]ers?|spectrum)\\b", "meter" }, { L"\\b(wider|width|stereo)\\b", "stereo" }, { L"\\b(side.?chain|duck(ing|er)?|gates?)\\b", "sidechain" }
    };
    for (auto& [re, k] : kinds)
        if (has (t, re))
            return k;
    return {};
}

// the library of free plug-ins: "which plugins should I use for drill?", "a good free reverb", "find plugins"
std::optional<LocalReply> freePlugins (const juce::String& q)
{
    const auto t = q.toLowerCase().trim();
    if (! aboutFreePlugins (t))
        return std::nullopt;
    const auto& lib = model::FreePlugins::builtIn();
    const auto go = [] (const juce::String& set, const juce::String& search, const juce::String& say) { return LocalReply { say, { js::obj ({ { "do", "plugins" }, { "set", set }, { "search", search } }) } }; };
    const auto bullet = juce::String (juce::CharPointer_UTF8 ("\n\xe2\x80\xa2 "));
    const auto kind = pluginKindIn (t.replace ("drum and bass", " ").replace ("drum & bass", " ").replace ("drum n bass", " ").replace ("lofi", " ").replace ("lo-fi", " "));
    const auto* set = lib.setIn (t);
    juce::String say;
    if (kind.isNotEmpty())
    {
        // the ones Beatbench picks most often come first, for this genre above all
        std::vector<std::pair<int, const model::FreePlugin*>> best;
        for (auto* p : lib.search ({}, kind))
        {
            int n = 0;
            for (auto& s : lib.sets())
                if (std::any_of (s.picks.begin(), s.picks.end(), [p] (auto& k) { return k.id == p->id; }))
                    n += s.id == (set != nullptr ? set->id : juce::String ("start")) ? 10 : 1;
            if (set != nullptr && p->genres.contains (set->genre))
                n += 2;
            best.emplace_back (n, p);
        }
        std::stable_sort (best.begin(), best.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        const auto title = model::FreePlugins::kindTitle (kind);
        say << (title == "EQ" ? title : title.toLowerCase()) << " plug-ins that are free and good" << (set != nullptr && set->genre.isNotEmpty() ? " for " + set->title : juce::String()) << ":";
        say = say.substring (0, 1).toUpperCase() + say.substring (1);
        for (size_t i = 0; i < std::min<size_t> (4, best.size()); ++i)
            say << bullet << "**" << best[i].second->name << "**: " << best[i].second->what.trimCharactersAtEnd (".") << (best[i].second->canInstall() ? " (installs from here)" : "");
        return go ({}, title.upToFirstOccurrenceOf (" ", false, false).toLowerCase(), say + "\nThe window that just opened has all " + juce::String (static_cast<int> (best.size())) + ", with where to get them.");
    }
    const bool general = set == nullptr;
    if (general)
        set = lib.set ("start");
    say << (general ? juce::String ("These free plug-ins are good in every song:") : set->genre.isNotEmpty() ? "My picks for " + set->title + ", all free:" : set->title + ", all free:");
    for (size_t i = 0; i < std::min<size_t> (6, set->picks.size()); ++i)
        if (auto* p = lib.find (set->picks[i].id))
            say << bullet << "**" << p->name << "** (" << (model::FreePlugins::kindTitle (p->kind) == "EQ" ? juce::String ("EQ") : model::FreePlugins::kindTitle (p->kind).toLowerCase()) << "): " << set->picks[i].why;
    say << "\nThe window that just opened has the rest and where to get them." << (general ? " Tell me a genre (\"plugins for drill\") for picks that fit it." : "");
    return go (set->id, {}, say);
}

// the tutorial: "teach me to make a drill beat", "tutorial", "stop the tutorial"
std::optional<LocalReply> lesson (const juce::String& q)
{
    static bool asked = false; // it asked which genre: a bare name is the answer (message thread only)
    auto t = q.toLowerCase().trim();
    if (const auto ex = exampleIn (t))
        t = ex->rest.toLowerCase();
    const bool was = std::exchange (asked, false);
    const auto genre = lessonGenreIn (t);
    const auto go = [] (const juce::String& g, const juce::String& say) { return LocalReply { say, { js::obj ({ { "do", "lesson" }, { "genre", g } }) } }; };
    if (has (t, L"\\b(tutorials?|lessons?|walkthrough)\\b") && has (t, L"\\b(stop|end|close|quit|exit|leave|cancel|hide|finish)\\b"))
        return go ("stop", "Closed the tutorial. Say \"continue the tutorial\" to go on where you were.");
    if (has (t, L"\\b(tutorials?|lessons?|walkthrough)\\b") && has (t, L"\\b(continue|resume|go on|carry on|back to|reopen)\\b"))
        return go ("continue", "Here's where you left off.");
    // what is to be made has to be a beat (not "teach me about sidechain" or "how do I make a bass line")
    const bool beat = has (t, L"\\b(beats?|songs?|tracks?|instrumentals?|music|type beat)\\b")
                   || (genre.isNotEmpty() && has (t, L"\\b(make|making|create|creating|produce|producing|build|building|start|do)\\b"));
    const bool teach = has (t, L"\\b(teach|learn|tutorials?|lessons?|walk ?through|walk me|guide me|step.?by.?step|show me how|explain how|how (do|can|would|should) (i|you|we|u)|how to|help me (learn|understand))\\b");
    // (a drum and bass beat isn't a question about drums)
    const bool part = has (t.replace ("drum and bass", " ").replace ("drum & bass", " ").replace ("drum n bass", " "), L"\\b(drums?|bass ?lines?|melod(y|ies)|chords?|808s?|hats?|kicks?|snares?|louder|longer|shorter|faster|slower|export|bounce|render|mp3|wav|save|record|open|import|share|send|sound|vocals?|mix|master)\\b");
    const bool plain = has (t, L"^(the |a |an |start |open |begin |give me |i want |show |show me )*(beat |beginner'?s? |full )*(tutorials?|lessons?)( mode| please)?[!. ]*$") || has (t, L"\\btutorial mode\\b");
    if (plain || (teach && ! part && (beat || (genre.isNotEmpty() && has (t, L"\\b(tutorials?|lessons?)\\b")))))
    {
        if (genre.isEmpty())
        {
            asked = true;
            return go ({}, "Which genre? Pick one in the window that just opened, or tell me here. I'll take you through a whole beat: where to click and why, while you choose the sounds and place the notes.");
        }
        return go (genre, "Let's make a " + makeLesson (genre).title.toLowerCase().replace ("r&b", "R&B").replace ("uk ", "UK ") + " beat together. Follow the card: it says what to do and rings what to click. The outlined steps and notes are only suggestions, so use your own ideas. "
                          "\"Show me\" does a part for you, and you can ask me things while you work.");
    }
    if (was && genre.isNotEmpty() && juce::StringArray::fromTokens (t, " ", "").size() <= 5)
        return go (genre, "Good choice. Follow the card: it says what to do and rings what to click.");
    return std::nullopt;
}

// Beatbattles: "start a beat battle", "add all the battle sounds", "I'm done with the battle"
std::optional<LocalReply> battle (const juce::String& q)
{
    const auto t = cleaned (q).toLowerCase();
    if (! has (t, L"\\bbattles?\\b|\\bbeat.?battles?\\b") || isQuestion (t) || has (t, L"\\bhow (do|to|can)\\b"))
        return std::nullopt;
    const auto go = [] (const char* what, const juce::String& say) { return LocalReply { say, { js::obj ({ { "do", "battle" }, { "what", what } }) } }; };
    if (has (t, L"\\b(finish(ed)?|end|stop|done|over|quit|leave|close|complete|clear|remove|delete|get rid of|cancel)\\b"))
        return go ("finish", "Finishing the battle: its sounds go away, except the ones your song uses.");
    if (has (t, L"\\b(import|load|bring in|open|get|choose|pick)\\b.*\\b(kit|zip|sounds?|samples?|files?)\\b"))
        return go ("import", "Pick the kit's ZIP file, or single sounds. While a battle is on, a kit you download from the site also comes in by itself.");
    if (has (t, L"\\b(add|use|put)\\b.*\\b(kit|sounds?|samples?|all|everything)\\b"))
        return go ("add", "Putting the battle's sounds on channels of their own in the rack.");
    return go ("start", "Opening beat-battle.net in your web browser. Start a battle there and press **Download ZIP**: the kit appears under Beatbattles in the browser on the left by itself. Say \"finish the battle\" when you're done.");
}

// "listen to a song", "analyse this mp3", a link to a song
std::optional<LocalReply> listening (const juce::String& q)
{
    const auto t = cleaned (q).toLowerCase();
    const auto go = [] (const char* what, const juce::String& say) { return LocalReply { say, { js::obj ({ { "do", "hear" }, { "what", what } }) } }; };
    if (isSongLink (q))
        return LocalReply { "I can't take songs from links, those sites don't allow it. But I can listen: open the song in your browser, press play, then press **Listen** below. After about 20 seconds I know its tempo, key, chords and drums. You can keep working meanwhile. If you have the song as a file, drop it here: that's even quicker.", {} };
    if (has (q.toLowerCase().trim(), L"^(do you|will|how (?:do|can|would)|is it possible)\\b.*\\b(learn from|learn a|analy[sz]e|copy the feel of|understand|work out)\\b.*\\b(an?|the|my|real|other|whole|existing|favou?rite) (\\w+ )?(songs?|tracks?|mp3s?|audio)\\b") && ! has (t, L"\\b(arrange|write|make|mix|structure)\\b"))
        return LocalReply { "Yes. Drop the song's file on this panel (MP3, M4A, MP4, WAV, FLAC or Ogg), or play it in your browser and press **Listen** below. I work out its tempo, swing, key, chords, drums and where it grows, on this computer, while you keep working. Then I can make something new with that feel, or give it to your beat.", {} };
    const bool song = has (t, L"\\b(songs?|tracks?|mp3s?|mp4s?|m4as?|wavs?|music|tunes?|audio( file)?|recording|browser|youtube|spotify|computer|pc)\\b");
    if (has (t, L"\\b(stop|quit|cancel) listening\\b"))
        return go ("stop", "Stopped listening.");
    if (isQuestion (t) || has (t, L"^(how|where|what|why|when|does|is|are)\\b") || has (t, L"\\b(my|the) (beat|project|pattern|mix)\\b"))
        return std::nullopt;
    if ((song && has (t, L"^(can you |could you |please |i want you to |i'?d like you to |let'?s |now )*(listen|hear)\\b")) || has (t, L"^(start listening|listen( now| up)?|listen to (this|that|it|what('?s| is) playing|what i('?m| am) (playing|hearing)))$"))
        return go ("listen", "I'm listening. Play the song in your browser or music app now, from a part with drums if you can. It takes about 20 seconds, and you can keep working.");
    if (song && has (t, L"\\b(analy[sz]e|learn from|work out|figure out|pick apart|examine|study|check out|use|load|open|pick|choose|send you|give you)\\b") && has (t, L"\\b(a|an|this|that|some|my|from) (\\w+ )?(songs?|tracks?|mp3s?|mp4s?|m4as?|wavs?|tunes?|audio( file)?|recording)\\b") && has (t, L"\\b(analy[sz]e|learn from|work out|figure out|pick apart|examine|study|check out|send you|give you)\\b"))
        return go ("file", "Pick the song's file (MP3, M4A, MP4, WAV, FLAC or Ogg). You can also drop it on this panel. It stays on your computer.");
    return std::nullopt;
}

// where the project keeps what an action sets
double valueOf (const juce::var& S, const Talk::Change& c)
{
    if (c.channel.isEmpty())
        return js::toNumber (js::get (S, c.field.toRawUTF8()));
    const auto ch = model::isMixKey (c.field.startsWith ("eq") ? juce::String ("eq") : c.field) ? model::mixOf (S, model::stripIn (S, c.channel)) : model::chan (S, c.channel);
    if (c.field.startsWith ("eq"))
        return js::toNumber (js::get (ch, "eq")[c.field.getTrailingIntValue()]);
    const auto v = js::get (ch, c.field.toRawUTF8());
    return js::isNullish (v) ? c.before : js::toNumber (v);
}
juce::var actionFor (const Talk::Change& c, double v)
{
    if (c.act == "tempo")
        return obj ({ { "do", "tempo" }, { "bpm", v } });
    if (c.act == "swing")
        return obj ({ { "do", "swing" }, { "amount", v } });
    if (c.channel.isEmpty())
        return obj ({ { "do", "master" }, { c.act.toRawUTF8(), v } });
    if (c.field.startsWith ("eq"))
        return obj ({ { "do", "mix" }, { "channel", c.channel }, { "eq", obj ({ { c.act.toRawUTF8(), v } }) } });
    return obj ({ { "do", "mix" }, { "channel", c.channel }, { c.act.toRawUTF8(), v } });
}
struct Knob
{
    const char *act, *field, *say;
    double lo, hi, usual;
};
const std::vector<Knob>& knobs()
{
    static const std::vector<Knob> k { { "vol", "vol", "volume", 0, 1, .8 }, { "pan", "pan", "pan", -1, 1, 0 }, { "reverb", "rev", "reverb", 0, 1, 0 }, { "delay", "dly", "delay", 0, 1, 0 }, { "tone", "tone", "tone", 0, 1, .6 }, { "drive", "drv", "drive", 0, 1, 0 },
                                       { "width", "wid", "width", 0, 1, 0 }, { "tune", "tune", "pitch", -24, 24, 0 }, { "attack", "att", "attack", 0, 1, 0 }, { "release", "rel", "length", 0, 1, 1.0 / 3 }, { "low", "eq0", "low end", -12, 12, 0 }, { "mid", "eq1", "mids", -12, 12, 0 }, { "high", "eq2", "highs", -12, 12, 0 } };
    return k;
}
std::vector<Talk::Change> changesIn (const juce::Array<juce::var>& acts, const juce::var& S)
{
    std::vector<Talk::Change> out;
    const auto add = [&] (Talk::Change c, double after)
    {
        c.before = valueOf (S, c);
        c.after = after;
        for (auto& x : out)
            if (x.channel == c.channel && x.field == c.field)
            {
                x.after = after;
                return;
            }
        out.push_back (c);
    };
    for (auto& a : acts)
    {
        const auto what = js::get (a, "do").toString();
        if (what == "tempo")
            add ({ "tempo", {}, "tempo", "bpm", 0, 0 }, js::toNumber (js::get (a, "bpm")));
        else if (what == "swing")
            add ({ "swing", {}, "swing", "swing", 0, 0 }, js::toNumber (js::get (a, "amount")));
        else if (what == "master" && ! js::isNullish (js::get (a, "vol")))
            add ({ "vol", {}, "master volume", "master", 0, 0 }, js::toNumber (js::get (a, "vol")));
        else if (what == "mix")
        {
            const auto c = model::chan (S, js::get (a, "channel"));
            if (! js::truthy (c))
                continue;
            const auto eq = js::get (a, "eq");
            for (auto& k : knobs())
                if (const auto v = js::get (juce::String (k.field).startsWith ("eq") ? eq : a, k.act); ! js::isNullish (v))
                    add ({ k.act, js::get (c, "id").toString(), "the " + js::get (c, "name").toString() + "'s " + k.say, k.field, k.usual, 0 }, js::toNumber (v));
        }
    }
    return out;
}

// "a bit more", "too much": the same knobs further, or part of the way back
std::optional<LocalReply> further (const juce::String& t, const juce::var& S)
{
    auto& k = talk();
    std::erase_if (k.changes, [&S] (auto& c) { return c.channel.isNotEmpty() && ! js::truthy (model::chan (S, c.channel)); });
    if (k.changes.empty())
        return std::nullopt;
    const bool loudness = std::any_of (k.changes.begin(), k.changes.end(), [] (auto& c) { return c.name.endsWith ("volume"); });
    const bool rose = k.changes.front().after > k.changes.front().before;
    constexpr auto much = L"(?:(?:just |only |maybe |even |still |and )*(?:a (?:little |tiny )?(?:bit|touch|tad|hair)|a little|slightly|a lot|much|way|lots|tiny bit)? ?)";
    const auto is = [&] (const juce::String& words) { return has (t, (L"^" + std::wstring (much) + L"(?:" + words.toWideCharPointer() + L")(?: please| now| still)?$").c_str()); };
    int way = 0;
    if (is ("more(?: (?:of )?(?:that|it|this))?|further|again|(?:do )?(?:that|it) (?:again|more)|one more time|once more|keep going|go on|continue|not enough|(?:still |that'?s )?not (?:[a-z]+ )?enough|more than that|double (?:it|that)"))
        way = 1;
    else if (is ("less(?: (?:of )?(?:that|it|this))?|too much|(?:that'?s |it'?s )?(?:a (?:little |tiny )?bit |a little |way |far |now )?too much(?: now)?|not (?:so|that|as|this) much|(?:tone|dial) (?:it|that) (?:down|back)|back (?:off|a bit)|halfway back|go back a (?:bit|little)|overdone|over the top"))
        way = -1;
    else if (loudness && is (rose ? "louder|up|turn it up" : "quieter|softer|down|turn it down|lower"))
        way = 1;
    else if (loudness && is (rose ? "quieter|softer|down|lower|turn it down|not (?:so|that|this) loud|(?:it'?s |that'?s )?(?:now )?too loud(?: now)?" : "louder|up|turn it up|not (?:so|that|this) quiet|(?:it'?s |that'?s )?(?:now )?too quiet(?: now)?"))
        way = -1;
    if (way == 0)
        return std::nullopt;
    const double much2 = has (t, L"\\b(bit|little|slightly|touch|tad|hair|tiny)\\b") ? .5 : has (t, L"\\b(a lot|much more|way|lots|double)\\b") ? 2 : 1;
    LocalReply out;
    juce::StringArray said;
    for (auto& c : k.changes)
    {
        const double now = valueOf (S, c), step = c.after - c.before;
        double lo = 0, hi = 1;
        for (auto& x : knobs())
            if (c.channel.isNotEmpty() && c.field == x.field)
            {
                lo = x.lo;
                hi = x.hi;
            }
        if (c.act == "tempo")
        {
            lo = 40;
            hi = 240;
        }
        if (c.act == "swing")
            hi = .6;
        if (c.field == "master")
            hi = 1.2;
        const double by = (juce::exactlyEqual (step, 0.0) ? 0 : step) * (way > 0 ? much2 : -.5 * much2);
        const double v = juce::jlimit (lo, hi, std::round ((now + by) * 1000) / 1000);
        if (juce::exactlyEqual (v, now))
            continue;
        out.actions.add (actionFor (c, v));
        c.after = v; // ("a bit more" once more goes on from here, by as much)
        c.before = v - step;
        if (said.size() < 3)
            said.add (c.name + " is at " + (c.act == "tempo" ? juce::String (v) + " BPM" : c.field == "tune" ? juce::String (v, 0) + " semitones" : c.field.startsWith ("eq") ? juce::String (v, 1) + " dB" : juce::String (juce::roundToInt (v / (c.act == "swing" ? .6 : 1.0) * 100)) + "%"));
    }
    if (said.isEmpty())
        return LocalReply { "That's as far as it goes.", {} };
    const auto s = said.joinIntoString (", ");
    out.say = juce::String (way > 0 ? "Further: " : "Back a little: ") + s + ".";
    return out;
}

std::optional<SongFeel>& heardFeel()
{
    static std::optional<SongFeel> f;
    return f;
}
} // namespace

const std::optional<SongFeel>& lastHeard() { return heardFeel(); }

void forgetTalk()
{
    talk() = {};
    usedSounds().clear();
    heardStyle().reset();
    heardFeel().reset();
}

juce::String heard (const SongFeel& f)
{
    if (! f.valid())
        return "I couldn't make out a beat or a key in that. A part with drums and chords works best, at least 20 seconds of it.";
    // an artist it knows: their sounds, with this song's beat, key and chords
    const auto known = f.name.isNotEmpty() ? exampleIn ("a beat like " + f.name) : std::nullopt;
    auto style = f.style (known && known->style.id != "heard" ? &known->style : nullptr);
    heardStyle() = style;
    heardFeel() = f;
    talk().offer = "make a beat like it";
    return f.about() + "\n\nThis is an estimate from listening, so correct me if the tempo or key is off. I can make something new with that feel (its own melody and bass line, my own sounds). Say \"make a beat like it\", or \"make my beat sound like it\" to change what you have.";
}

bool isSongLink (const juce::String& text)
{
    return has (text.toLowerCase(), L"(youtu\\.be/|youtube\\.com/|spotify\\.com/|spotify:track|soundcloud\\.com/|music\\.apple\\.com/|tidal\\.com/|deezer\\.com/|bandcamp\\.com|tiktok\\.com/)");
}

bool aboutListening (const juce::String& text) { return listening (text).has_value(); }

LocalReply carryOut (const juce::StringArray& commands, const juce::var& S, juce::Random& rnd, juce::StringArray* missed)
{
    juce::StringArray lost, said;
    auto out = carry (commands, S, rnd, lost, said);
    if (missed != nullptr)
        missed->addArray (lost);
    out.say = said.joinIntoString (" ");
    return out;
}

BeatIdea beatIdea (const juce::String& text, juce::Random& rnd, const juce::String& notThis)
{
    BeatIdea out;
    auto t = text.toLowerCase();
    const auto called = [] (const char* name) -> const Style*
    {
        for (auto* list : { &mapStyles(), &genreStyles() })
            for (auto& s : *list)
                if (s.id.equalsIgnoreCase (name))
                    return &s;
        return nullptr;
    };
    // (the map of music has no hardtekk: hard techno with its bass off the beat)
    const bool tekk = has (t, L"\\b(hard.?)?tek{1,3}(no)?\\b|\\bhard.?tek{1,3}\\b|\\bfree.?tek\\w*\\b");
    const auto ex = tekk ? std::nullopt : exampleIn (text);
    std::optional<Style> style;
    if (ex)
        style = ex->style;
    else if (tekk)
    {
        if (const auto* s = called ("hard techno"))
            style = *s;
        if (style)
            style->name = style->kind = "Hardtekk";
    }
    else if (namesGenre (t))
    {
    }
    else if (const auto* s = styleForMood (t, rnd))
    {
        style = *s;
        out.moodOnly = true;
    }
    out.named = style || namesGenre (t);
    if (! out.named)
    {
        // any style, but not the one there is
        static const std::vector<const char*> any { "deep house", "dark trap", "uk drill", "boom bap", "lofi", "melodic techno", "liquid", "synthwave", "jersey club", "afrobeats", "phonk", "2-step", "disco", "chiptune", "reggaeton", "tech house", "future bass", "plugg", "trap soul", "uplifting trance", "amapiano", "hyperpop" };
        for (int go = 0; go < 30 && ! style; ++go)
            if (const auto* s = called (pick (any, rnd)); s != nullptr && ! (notThis.isNotEmpty() && notThis.containsIgnoreCase (s->name)))
                style = *s;
    }
    const auto b = beatFor (t, rnd, style ? &*style : nullptr);
    if (! style)
        if (const auto* s = styleOfTag (b.tag))
            style = *s;
    if (style)
        out.style = *style;
    out.name = ex && ex->song.isNotEmpty() ? ex->song + " style" : ! style ? (b.tag.isEmpty() ? b.name : b.tag.substring (0, 1).toUpperCase() + b.tag.substring (1)) : style->kind.isEmpty() ? style->name : style->name.equalsIgnoreCase (style->kind) ? style->kind : style->name + " style";
    out.name = out.name.substring (0, 1).toUpperCase() + out.name.substring (1);
    out.bpm = tekk && ! has (t, L"\\d{2,3}") ? 155 + rnd.nextInt (4) * 5 : b.bpm;
    out.tempoSaid = has (t, L"\\b\\d{2,3} ?bpm\\b|\\b(at|tempo( of)?|bpm( of)?) \\d{2,3}\\b");
    out.drums = b.parts;
    out.bass = tekk ? juce::String ("--x---x---x---x-") : b.bass;
    out.chords = b.chords;
    out.lead = b.lead;
    out.key = keyFrom (t);
    return out;
}

bool helperKnows (const juce::String& text, const juce::var& project)
{
    juce::Random any (1);
    if (graphWords (text, project, any))
        return true;
    if (juce::StringArray::fromTokens (text.trim(), " \n\t", "").size() > 16)
        return false;
    for (auto& said : { cleaned (text), cleaned (plainer (text)) }) // (either reading: "plainer" can take a request apart)
    {
        if (noteRequest (said.toLowerCase(), project))
            return true;
        if (const auto ex = exampleIn (said); ex && (asksToMake (said) || has (said.toLowerCase(), L"^(make|create|write|produce|cook|build|give me|do)\\b"))
                                              && ! has (ex->rest.toLowerCase(), L"[,;]|\\b(and|then|but|also|plus|without|except)\\b"))
            return true;
    }
    return false;
}

bool aboutFreePlugins (const juce::String& text)
{
    const auto t = text.toLowerCase();
    const bool named = has (t, L"\\b(plug.?ins?|vsts?|vst ?3s?)\\b");
    const bool freeOne = has (t, L"\\b(free|good|best) (\\w+ ){0,2}(synths?|reverbs?|eqs?|compressors?|limiters?|auto.?tune|vocoders?|samplers?|serum)\\b") && has (t, L"\\bfree\\b");
    if (! named && ! freeOne)
        return false;
    // (not how to load, scan or remove one, nor what a plug-in is)
    if (has (t, L"\\b(scan(ning)?|crash\\w*|broken|remove|delete|uninstall|bypass|automate|missing|load(ing)?|window|where (is|are|do) my|my plug.?ins?)\\b") || has (t, L"^(what('s| is| are) (a |an )?(vst|plug.?in)s?\\W*$|what does)") || has (t, L"\\bhow (do|can|to|would)\\b.*\\b(add|use|open|put|install)\\b"))
        return false;
    return freeOne || has (t, L"\\b(which|what|best|good|great|recommend\\w*|suggest\\w*|free|need|should|find|show|library|list|download|get|any|for|more|essential|must.?have|cool)\\b") || has (t, L"^(open |the )*(free )?(plug.?ins?|vsts?)\\W*$");
}

// mixing and mastering by ear (mix/Finish): "master my song", "make it as loud as real songs", "mix it like that song"
std::optional<LocalReply> finishing (const juce::String& q)
{
    auto t = q.toLowerCase().trim().trimCharactersAtEnd (".!? ");
    for (auto* polite : { "please ", "hey ", "now ", "ok ", "okay ", "can you ", "could you ", "would you ", "please ", "just ", "i want you to ", "i want to ", "i'd like to ", "let's ", "help me " })
        if (t.startsWith (polite))
            t = t.substring (juce::String (polite).length()).trimStart();
    if (t.endsWith (" please"))
        t = t.dropLastCharacters (7);
    const auto act = [] (bool balance, bool master, const char* loud, bool like, const juce::String& say)
    {
        auto a = js::obj ({ { "do", "finish" }, { "balance", balance }, { "master", master }, { "loud", loud } });
        if (like)
            js::set (a, "like", "song");
        return LocalReply { say, { a } };
    };
    const juce::String undo = " When it's done you can switch between before and after, and one undo takes it back.";
    if (has (t, L"^(turn|switch|take|remove|get rid of)\\b.*\\b(finish|mastering|master (stage|chain|effect))\\b( off| again)*$|^(unmaster|un-master)\\b"))
        return LocalReply { "The finish is off: the master is as loud as the mix itself again. The channels stay as they are.", { js::obj ({ { "do", "finish" }, { "off", true } }) } };
    if (has (t, L"^(how|what|why|when|where|which|who|is|are|do|does|did|should|will|tell me|explain)\\b"))
        return std::nullopt;
    const bool verb = has (t, L"^(make|get|bring|master|mix|finish|match|want|i want|i need|need|have|let|turn|give|prepare|balance|set|eq)\\b");
    const bool club = has (t, L"\\bclubs?\\b"), stream = has (t, L"\\b(spotify|apple music|streaming|stream|youtube|tidal|deezer)\\b");
    const char* loud = club ? "very" : stream ? "streaming" : "loud";
    if (verb && has (t, L"\\b(master\\w*|mix(ed|ing)?|loud(er|ness)?|tone|balance|eq|sonics?)\\b") && has (t, L"\\b(like|as|match\\w*|same|to|of)\\b.{0,24}\\b(that|this|the|my) (other |last )?(song|track|reference|file|mp3|one i (sent|dropped|played)|record)\\b|\\b(like|as|match) (that|it|that one)$")
        && ! has (t, L"\\b(kick|snare|hats?|bass|808|lead|pad|melody|vocals?|drums?|chords?|clap)\\b"))
    {
        if (lastHeard())
            return act (true, true, "loud", true, "I'm mixing and mastering it towards " + (lastHeard()->name.isNotEmpty() ? "\"" + lastHeard()->name + "\"" : juce::String ("the song you played")) + ": its balance of bass, mids and treble"
                                                     + (lastHeard()->sound.valid() ? ", and how loud it is." : ".") + undo);
        if (has (t, L"\\b(song|track|reference|file|mp3|record)\\b"))
            return LocalReply { "I haven't heard a song yet. In the window I opened, press \"Choose a song...\" and pick the one to sound like, then press Finish the song.", { js::obj ({ { "do", "finish" }, { "open", true } }) } };
    }
    const bool likeReal = verb && has (t, L"\\b(loud|louder|volume|quality|sound|sounds?|finished|full|professional)\\b") && has (t, L"\\b(as|like|than)\\b.*\\b(real|other|released?|professional|pro|finished|commercial|radio|normal|spotify|famous|major label) (\\w+ )?(songs?|tracks?|music|ones|records?|releases?|beats?)\\b|\\bas loud as (other|real|everyone|everything|songs|music)");
    const bool ready = has (t, L"\\b(ready|master\\w*|mix\\w*|loud enough|prepare)\\b.{0,30}\\bfor (spotify|apple music|streaming|youtube|soundcloud|tiktok|instagram|release|releasing|radio|(the )?clubs?|upload\\w*|posting)\\b") && verb;
    const bool master = has (t, L"^(mix(ing)? and |mixdown and |mix & )?master(ing)?( (it|this|that|up|my|the|our|whole|full|beat|song|track|mix|loop|thing|properly|for me|now|professionally))*$|^(do|start|run|apply) (the |a |some )?(mix and |mixing and )?master(ing)?( .{0,12})?$");
    const bool finish = has (t, L"^finish (up )?(mixing|the mix|the mixing|my mix|the sound|mixing and mastering)( .{0,16})?$|^(auto|automatic(ally)?) (mix|master)\\b");
    const bool balance = has (t, L"^(balance|even out|level out|fix|set|sort out) (out )?((all )?(the |my )?)(levels|volumes|channel volumes|channels|balance|mix balance)( .{0,16})?$|^balance (the |my )?(mix|song|beat|track|it)$");
    if (balance)
        return act (true, false, loud, false, "I'm listening to every channel now, then I'll set how loud each one is and where it sits." + undo);
    if (master && ! has (t, L"^(mix|do|start|run|apply)"))
        return act (false, true, loud, false, "I'm listening to the whole song now, then I'll set its tone and make it as loud as " + juce::String (club ? "a club track" : stream ? "streaming services play it" : "released songs") + ", without crackle." + undo);
    if (likeReal || ready || master || finish)
        return act (true, true, loud, false, "I'm listening to your song now. I'll balance the channels, set the tone and make it as loud as " + juce::String (club ? "a club track" : stream ? "streaming services play it (-14 LUFS)" : "released songs") + ", without crackle." + undo);
    return std::nullopt;
}

// "vox pattern", "a pattern for the kalimba", "write a melody on vox ah", "make a part for it": something to play for one channel
// that isn't one of the usual parts (the lead, the bass, the chords and the drums have writers of their own). Says it the way
// the group writer knows ("make a pattern for them", them being this channel); empty: not that.
static juce::String partForOne (const juce::String& t, const juce::var& S, Talk& k)
{
    using words::match, words::targetsIn, words::besidesNames, words::idOf, words::catOf, words::drumCats, words::soundFor, words::soundNameOf, words::plain;
    static constexpr auto of = L"^(?:(?:please |can you |now )?(?:make|write|create|do|add|give|build|compose|generate|i want|i need)\\s+)?(?:me\\s+)?(?:(?:an?|the|some|another|new|different|good|nice|cool)\\s+)*(patterns?|parts?|melody|rhythm|riff|notes)\\s+(?:for|on|with|using)\\s+(?:(?:the|my|that|this|new)\\s+)*(.+)$";
    static constexpr auto named = L"^(?:(?:please |can you |now )?(?:make|write|create|do|add|give|build|compose|generate|i want|i need)\\s+)?(?:me\\s+)?(?:(?:an?|the|my|some|another|new)\\s+)*(.+?)\\s+(patterns?|parts?|melody|rhythm|riff|notes)$";
    juce::String who, what;
    if (const auto m = match (t, of); ! m.isEmpty())
    {
        what = m[1];
        who = m[2].trim();
    }
    else if (const auto n = match (t, named); ! n.isEmpty())
    {
        who = n[1].trim();
        what = n[2];
    }
    else
        return {};
    // (these are understood already, or name no channel)
    if (has (who, L"^((lead|main) )?(leads?|melod(y|ies)|bass( ?line)?|808s?|chords?|pads?|drums?( kit)?|beats?|song|synths?|verse|chorus|intro|outro|drop|bridge|vocals?|voice|sing(er|ing)|everything|all|them|these|those|both|counter.*|top.*|call.*)$") || has (who, L"\\b(and|but|then|,|bars?|bpm|key|minor|major|like|style)\\b"))
        return {};
    juce::var ch;
    if (has (who, L"^(it|that|this|this one|that one|that channel|this channel|channel)$"))
        ch = k.about.size() == 1 ? model::chan (S, k.about.front()) : juce::var();
    else if (const auto tg = targetsIn (who, S); tg.list.size() == 1 && ! tg.all && besidesNames (who, S).isEmpty())
        ch = tg.list.front();
    if (js::truthy (ch))
    {
        if (const auto type = js::get (ch, "type").toString(); type == "vocal" || type == "audio")
            return {};
        k.group = k.about = { idOf (ch) };
        return juce::String (what == "melody" && ! drumCats().contains (catOf (ch)) ? "make a melody" : "make a pattern") + " for them";
    }
    // none yet, but a sound of that name: added first
    if (const auto id = soundFor (who); id.isNotEmpty() && (who == "vox" || plain (soundNameOf (id)) == plain (who)))
        return "add 1 " + who + " and make a pattern for them";
    return {};
}

LocalReply local (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    if (auto f = finishing (q))
        return *f;
    if (auto g = graphWords (q, S, rnd)) // (music from equations)
        return *g;
    if (auto v = vocalWords (q)) // (typed words made into a vocal)
        return *v;
    if (auto h = listening (q)) // ("can you learn from a song" isn't "teach me")
        return *h;
    if (auto p = freePlugins (q))
        return *p;
    if (auto l = lesson (q))
        return *l;
    if (auto b = battle (q))
        return *b;
    auto& k = talk();
    const auto offer = std::exchange (k.offer, juce::String());
    k.fresh = true;
    const auto t = cleaned (q).toLowerCase(), said = q.toLowerCase().trim();
    auto asked = q;
    k.instead.reset();
    const auto remember = [&] (const LocalReply& r)
    {
        // an answer that suggests something: "yes, do that"
        if (r.actions.isEmpty())
        {
            const auto rest = r.say.fromFirstOccurrenceOf ("Say \"", false, true);
            const auto one = rest.upToFirstOccurrenceOf ("\"", false, false);
            if (one != "help")
                k.offer = one;
        }
        return r;
    };
    if (offer.isNotEmpty() && has (said, L"^((yes|yeah|yep|yup|yea|sure|ok(ay)?|alright|please|go ahead|go for it|do (it|that)|let'?s (do (it|that)|go)|sounds good|add (it|that)|try (it|that)|good idea|bet|great|perfect|cool)[ ,.!]*)+$"))
        asked = offer;
    else if (auto f = further (t, S))
        return *f;
    else if (k.text.isNotEmpty() && has (t, L"^(try again|again|another( one| take| version| try)?|(do|try) (it|that|this) again|one more( time)?|once more|something else|(give me |try )?(a )?different( one)?|different|redo (it|that)|do it again|next( one)?|more|even more|more of that|keep going|a new one|new one|(no|nah),? (another|try again).*|(give me |show me )?(another|something) (one|different))$"))
        asked = k.text;
    else if (k.text.isNotEmpty())
    {
        // "the same for the bass", "the pad too"
        std::wsmatch m;
        const std::wstring w (t.toWideCharPointer());
        static const std::wregex same (L"^(?:(?:do |and |also |now |make )*(?:the |it )?(?:same|that|this|it)(?: thing)?(?: again)? (?:for|with|to|on)|(?:and|also|now|what about|how about)) (.+?)(?: too| as well| also)?$|^(.+?) (?:too|as well|also)$");
        if (std::regex_search (w, m, same))
        {
            const juce::String name ((m.str (1) + m.str (2)).c_str());
            if (const auto tg = words::targetsIn (name, S); ! tg.list.empty() && words::besidesNames (name, S).isEmpty())
            {
                k.instead = tg;
                asked = k.text;
            }
        }
    }
    if (k.text.isEmpty() && has (t, L"^(do|the|now|and|also)? ?(the )?(same|that)( thing)? (for|with|to|on|again)\\b.*|^(do (that|it|this) again|again|once more|one more time)$"))
        return { "There's nothing to repeat yet in this chat. Ask for something first (\"more reverb on the lead\"), and then \"same for the pad\" or \"again\" does it once more.", {} };
    if (has (t, L"^((just |maybe |a )*(bit|little|lot|way|much|even|slightly)? ?)*(more|less|too much|not enough|further)$"))
        return { "More or less of what? Name it once, for example \"more reverb on the lead\", and then \"a bit more\" or \"too much\" is enough.", {} };
    if (offer.isEmpty() && has (t, L"^(add|do|use|try|make|keep|take) (that|it|this|them)( one)?$"))
        return { "Which one? Name what you'd like, for example \"add a flute\" or \"change the lead\".", {} };
    if (k.last.isNotEmpty() && has (t, L"^(what (did|have) you (do|done|change|changed)|what('?s| has) changed|what was that)\\b"))
        return { "The last thing I did: " + k.last, {} };
    // "bigger", after the pad was made louder
    if (asked == q && k.about.size() == 1 && has (t, L"^((a (little |tiny )?bit|a little|much|way|even|more|less|slightly|and|also|too) )*(\\w+er|punchy|dark|bright|soft|hard|wide|warm|simple|boring|busy)$") && ! has (t, L"\\b(faster|slower|another|other|never|whatever|louder|quieter|over|after|under)\\b"))
        asked = (has (t, L"\\btoo\\b") ? "it's " : "make it ") + words::replaced (t, L"^(and|also) ", L"");
    if (asked == q)
        if (const auto one = partForOne (t, S, k); one.isNotEmpty())
            asked = one;
    const auto wasAbout = k.about;
    auto r = localCore (asked, S, rnd);
    if (r.actions.isEmpty() && ! k.about.empty() && ! k.instead && t.length() < 40 && r.say.startsWith ("I didn't understand") && ! words::targetsIn (t, S).any())
    {
        // "and wider": what was talked about
        const auto more = localCore ("make it " + words::replaced (t, L"^(and|also|now|but|then|maybe) ", L""), S, rnd);
        if (! more.actions.isEmpty())
            r = more;
    }
    if (r.actions.isEmpty() && (r.say.startsWith ("I didn't understand") || (has (t, L"^(make|turn|change|give|put|get|let|have|move)\\b") && ! r.say.startsWith ("There"))))
        if (const auto tg = words::targetsIn (t, S); tg.list.empty() && tg.missing.isNotEmpty())
            r.say = "There's no " + soundName (tg.missing).toLowerCase() + " in this project. Say \"add a " + soundName (tg.missing).toLowerCase() + "\" to get one.";
    const bool other = k.instead.has_value();
    if (k.about.empty() && std::any_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return js::get (a, "do").toString() == "undo"; }))
        k.about = wasAbout; // ("change it back, and make it higher": still the lead)
    if (other)
        k.about.clear();
    for (auto& c : other ? k.instead->list : std::vector<juce::var>())
        k.about.push_back (words::idOf (c));
    k.instead.reset();
    bool did = false;
    for (auto& a : r.actions)
        if (const auto what = js::get (a, "do").toString(); ! juce::StringArray { "open", "undo", "redo", "play", "stop", "guide", "mode", "startAt", "metronome", "selectPattern", "loop" }.contains (what))
            did = true;
    if (did)
    {
        if (! other)
            k.text = asked;
        // (after a new beat, "again" is another beat, not a faster one)
        const bool made = std::any_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return juce::StringArray { "newPattern", "addChannel", "sound", "steps", "notes" }.contains (js::get (a, "do").toString()); });
        k.changes = made ? std::vector<Talk::Change>() : changesIn (r.actions, S);
    }
    k.last = r.actions.isEmpty() ? k.last : r.say;
    // a named artist or song: say what this is instead ("add it to the song" names none)
    if (researchCue (q) && ! exampleIn (cleaned (q)) && ! has (q.toLowerCase(), L"\\blike (an?|it'?s?|they('?re)?|that|this|the|you|i'?m?|we) ?") && std::none_of (genres().begin(), genres().end(), [&q] (auto& g) { return has (q.toLowerCase(), g.re); }) && has (q.toLowerCase(), L"\\b(style of|in the style|inspired|inspiration|sounds? like|vibe of|similar to|remix of|type beat|(beat|drums?|bass|chords?|melody|groove|something|vibe|style) like)\\b")
        && ! r.actions.isEmpty() && std::none_of (r.actions.begin(), r.actions.end(), [] (auto& a) { return js::get (a, "do").toString() == "sound"; }) && ! has (q.toLowerCase(), L"\\b(horror|movie|sad|happy|dream|dark|scary|video ?game|film|a real|a robot|garbage|trash)\\b"))
        r.say = "I don't know that artist or song, so here's a take of my own. Name a style and I'll get closer (\"a dark trap beat at 140\"). " + r.say;
    return remember (r);
}
} // namespace bb::assistant
