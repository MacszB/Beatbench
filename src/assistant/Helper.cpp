#include "assistant/Helper.h"

#include "assistant/HelperCommands.h"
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
    static const std::vector<std::vector<int>> major { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 3, 4, 0, 5 }, { 0, 3, 4, 3 } };
    static const std::vector<std::vector<int>> minor { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 } };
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
        { L"\\bjazz(y)?\\b", {}, { "Ride and brush", "jazz", 120, .5, { { "ride", "x---x-x-x---x-x-" }, { "hat", "----x-------x---" }, { "kick", "5-------5-------" } } } },
        { L"\\b(trance|euro.?dance|hard.?style)\\b", {}, { "Uplift", "trance", 138, 0, { { "kick", "x---x---x---x---" }, { "clap", "----x-------x---" }, { "openhat", "--x---x---x---x-" }, { "hat", "xxxxxxxxxxxxxxxx" } } } },
        { L"\\b(ambient|cinematic|film|soundtrack|epic|orchestral)\\b", {}, { "Slow swell", "cinematic", 80, 0, { { "tom", "x-------x--x----" }, { "crash", "x---------------" } } } },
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
Beat beatFor (const juce::String& t, juce::Random& rnd)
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
    std::wsmatch m;
    const std::wstring w (t.toWideCharPointer());
    if (std::regex_search (w, m, std::wregex (LR"((\d{2,3})\s*bpm)")))
        b.bpm = juce::jlimit (40, 240, std::stoi (m.str (1)));
    else if (has (t, L"\\b(slow)\\b"))
        b.bpm = std::round (b.bpm * .85);
    else if (has (t, L"\\b(fast|energetic|hype)\\b"))
        b.bpm = std::round (std::min (200.0, b.bpm * 1.1));
    if (has (t, L"\\b(real|live|acoustic|organic|recorded)\\b"))
    {
        // the recorded drums
        static const std::map<juce::String, juce::String> real { { "kick", "real-kick" }, { "snare", "real-snare" }, { "clap", "real-claps" }, { "hat", "real-hat" }, { "openhat", "real-hatopen" },
                                                                 { "rim", "real-cross" }, { "cowbell", "real-cowbell" }, { "shaker", "real-shaker" }, { "crash", "real-crash" }, { "ride", "real-ride" }, { "tom", "real-tomlow" } };
        for (auto& [s, st] : b.parts)
            if (const auto it = real.find (s); it != real.end())
                s = it->second;
    }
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
    bool sevenths = false, into = false; // into: the pattern that is open, not a new one
    std::vector<Chord> chords;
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

Request read (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    Request r;
    r.t = q.toLowerCase();
    const auto projScale = js::get (S, "scale").toString();
    const bool proj = projScale != "off" && model::scaleSteps (projScale) != nullptr;
    r.key = proj ? static_cast<int> (js::toNumber (S, "key")) % 12 : 9;
    r.scale = proj ? projScale : juce::String ("minor");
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
    r.sevenths = has (r.t, L"\\b(jazz(y|ier)?|neo.?soul|lush|7ths?|sevenths?|rich|lo.?fi|r ?(&|n) ?b|rnb|soul(ful)?|bossa|warm)\\b");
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
    for (auto& [re, sound] : names)
        if (has (r.t, re))
        {
            r.sound = model::findSound (sound);
            break;
        }
    // the chords everything follows
    r.chords = chordsNamed (q, r);
    if (r.chords.empty())
    {
        const bool major = r.scale == "major" || r.scale == "mixolydian" || r.scale == "major pentatonic";
        for (int d : prog (major ? "major" : "minor", rnd))
            r.chords.push_back (chordOn (r, d));
    }
    if (r.chords.size() > 8)
        r.chords.resize (8);
    return r;
}

juce::String channelFor (const Request& r, const juce::String& usual) { return r.sound.isNotEmpty() ? r.sound : usual; }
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
    for (size_t i = 0; i < r.chords.size(); ++i)
        for (size_t k = 0; k < r.chords[i].notes.size(); ++k)
        {
            int p = 48 + r.chords[i].notes[k];
            if (r.chords[i].notes[0] < 5)
                p += 12;
            notes.add (note (p, static_cast<double> (i) * each, each, .75));
        }
    return notes;
}
juce::Array<juce::var> bassNotes (const Request& r, int len)
{
    juce::Array<juce::var> notes;
    const double each = stepsEach (r, len);
    const bool simple = has (r.t, L"\\b(simple|long|slow|sub|808s?|sustained|held|ambient|minimal)\\b"), rolling = has (r.t, L"\\b(rolling|driving|techno|trance|fast|busy|synth.?wave|acid|galloping)\\b");
    const bool walking = has (r.t, L"\\b(walking|jazz(y)?|swing)\\b");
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
    static const std::vector<std::vector<int>> usual { { 0, 2, 3, 6, 8, 10, 12 }, { 0, 3, 6, 8, 11, 12, 14 }, { 0, 2, 4, 6, 7, 10, 12, 14 }, { 0, 1, 4, 6, 8, 9, 12 } };
    static const std::vector<std::vector<int>> calm { { 0, 6, 8, 12 }, { 0, 4, 10 }, { 0, 3, 8, 14 } };
    static const std::vector<std::vector<int>> busy { { 0, 1, 2, 4, 6, 7, 8, 10, 11, 12, 14 }, { 0, 2, 3, 4, 6, 8, 9, 10, 12, 13, 14, 15 } };
    const bool slow = has (r.t, L"\\b(simple|slow|calm|sparse|minimal|long|ambient|sad|emotional|gentle)\\b"), fast = has (r.t, L"\\b(fast|busy|complex|energetic|crazy|virtuos)\\b");
    const auto& rhythm = pick (fast ? busy : slow ? calm : usual, rnd);
    const int root = 60 + r.key - (r.key > 7 ? 12 : 0) + (has (r.t, L"\\bhigh\\b") ? 12 : has (r.t, L"\\b(low|deep)\\b") ? -12 : 0);
    juce::Array<juce::var> notes;
    int deg = pick (std::vector<int> { 0, 2, 4 }, rnd);
    std::vector<int> first; // the first bar's degrees: later bars echo them, with another ending
    for (int bar = 0; bar * 16 < len; ++bar)
        for (size_t i = 0; i < rhythm.size(); ++i)
        {
            if (bar > 0 && i + 2 < rhythm.size())
                deg = first[i];
            else if (i > 0 || bar > 0)
            {
                const int st = pick (std::vector<int> { -2, -1, -1, 1, 1, 2, 0, 3, -3 }, rnd);
                int nd = deg + st;
                if (nd < 0 || nd > 9)
                    nd = deg - st;
                deg = juce::jlimit (0, 9, nd);
            }
            if (i == rhythm.size() - 1)
                deg = pick (std::vector<int> { 0, 2, 4, size }, rnd);
            if (bar == 0)
                first.push_back (deg);
            const int next = i + 1 < rhythm.size() ? rhythm[i + 1] : 16, s = rhythm[i];
            notes.add (note (root + sc[static_cast<size_t> (deg % size)] + 12 * (deg / size), bar * 16 + s, std::max (1, std::min (next - s, slow ? 8 : 4)),
                             std::round ((.7 + rnd.nextDouble() * .25) * 100) / 100));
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

constexpr auto beatWord = L"\\b(beats?|drums?|grooves?|rhythms?|percussion|drum ?loops?)\\b";
constexpr auto chordWord = L"\\b(chords?|progressions?|harmon(y|ies))\\b";
constexpr auto bassWord = L"\\b(bass ?lines?|bass(?! (drum|guitar|house|music)))\\b";
constexpr auto melodyWord = L"\\b(melod(y|ies)|leads?|lead lines?|hooks?|tunes?|riffs?|solos?|top ?lines?|counter ?melody)\\b";
constexpr auto arpWord = L"\\b(arp|arps|arpeggios?|arpeggiat(ed|or))\\b";
constexpr auto wholeWord = L"\\b(something|anything|whatever|surprise me|a loop|an? idea|instrumental|(full|whole|complete|entire) (beat|loop|thing|pattern)|a bit of everything|jam|freestyle|banger)\\b";
constexpr auto songWord = L"\\b(songs?|tracks?|full arrangement|arrangement|whole song)\\b";
constexpr auto writeVerb = L"^(make|write|create|generate|compose|give me|gimme|cook up|cook|come up with|build|design|produce|do|start|get me|need|want|i need|i want|another|new|some|an?|surprise|improvise|freestyle|jam|drop (an?|some)|lay down|add|put|layer|throw in|play me|play an?|play some)\\b";

// `loose`: anything with one of the words will do (nothing else understood it)
std::optional<LocalReply> make (const juce::String& q, const juce::var& S, juce::Random& rnd, bool loose)
{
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
    const bool byName = ! chordsNamed (q, Request()).empty();
    wantChords = wantChords || (byName && ! wantBass && ! wantMelody && ! wantArp);
    const bool verb = has (t, writeVerb), song = has (t, songWord) && verb && ! has (t, L"\\b(to|in|into|on|of) (the|this|my) (song|track)\\b") && ! has (t, L"\\bvocal|audio|sampler\\b");
    const bool whole = (has (t, wholeWord) || (genre && ! wantBeat && has (t, L"\\bloops?\\b"))) && ! wantChords && ! wantBass && ! wantMelody && ! wantArp;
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

    auto r = read (q, S, rnd);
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
    const auto drums = [&] (const Beat& b, int length)
    {
        for (auto& [s, st] : b.parts)
            acts.add (obj ({ { "do", "steps" }, { "channel", s }, { "steps", juce::String::repeatedString (st, (length + 15) / 16) } }));
    };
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
        const auto b = beatFor (t, rnd);
        const bool hasBeat = all || wantBeat, hasChords = all || wantChords, hasBass = all || wantBass, hasMelody = all || wantMelody || wantArp;
        auto plainReq = r;
        plainReq.sound = {}; // (an instrument named goes to the melody, or the chords when there is none)
        const auto chordCh = ! hasMelody ? channelFor (r, "pad") : juce::String ("pad"), leadCh = channelFor (r, "lead");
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
                notesFor ("bass", bassNotes (r, len));
            if (hasMelody)
                notesFor (leadCh, mel());
            keyAct();
            finish ("rack");
            juce::StringArray what;
            if (hasBeat)
                what.add ("a " + b.tag + " beat at " + juce::String (b.bpm) + " BPM");
            if (hasBass)
                what.add ("a bass line");
            if (hasChords)
                what.add ("the chords " + chordNames());
            if (hasMelody)
                what.add (juce::String (wantArp ? "an arpeggio" : "a melody") + (r.sound.isNotEmpty() ? " on " + soundName (leadCh) : ""));
            const auto last = what[what.size() - 1];
            what.remove (what.size() - 1);
            out.say = "Here is " + what.joinIntoString (", ") + " and " + last + ", all in " + r.keyName() + ", " + where + ". Press Space to hear it. Ask again for another take, or tell me what to change (\"mute the melody\", \"make the pad quieter\").";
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
        part ("Song drums");
        drums (b, len);
        place (2, 4, 12);
        place (2, 20, 8);
        part ("Song bass");
        notesFor ("bass", bassNotes (r, len));
        place (3, 8, 20);
        part ("Song melody");
        notesFor (leadCh, mel());
        place (4, 8, 8);
        place (4, 20, 8);
        keyAct();
        acts.add (obj ({ { "do", "mode" }, { "value", "song" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "list" } }));
        out.say = "A 32-bar " + b.tag + " song sketch in " + r.keyName() + " at " + juce::String (b.bpm) + " BPM" + (firstBar > 1 ? ", after what you already have, from bar " + juce::String (firstBar) : juce::String())
                + ": the chords " + chordNames() + " alone, then drums, then bass and melody, a break without drums, everything again, and the chords to end. Each part is a pattern of its own, so change one and it changes everywhere.";
        return out;
    }
    if (wantBeat)
    {
        const auto b = beatFor (t, rnd);
        pattern (b.name, 16);
        drums (b, r.into ? curLen : 16);
        if (! r.into) // (the pattern that is open keeps its tempo)
        {
            acts.add (obj ({ { "do", "tempo" }, { "bpm", b.bpm } }));
            acts.add (obj ({ { "do", "swing" }, { "amount", b.swing } }));
        }
        finish ("rack");
        out.say = "Here is a **" + b.name + "** groove (" + b.tag + ")" + (r.into ? juce::String() : " at " + juce::String (b.bpm) + " BPM") + ", " + where + ". Press Space to hear it, then change any step you like.";
        return out;
    }
    if (wantArp)
    {
        const auto ch = channelFor (r, "pluck");
        pattern ("Arp " + model::noteNames()[static_cast<size_t> (r.key)], len);
        notesFor (ch, arpNotes (r, len));
        keyAct();
        finish ("roll");
        out.say = "An arpeggio over " + chordNames() + " on " + soundName (model::findSound (ch)) + ", " + where + ". Press Space to hear it.";
        return out;
    }
    if (wantChords)
    {
        const auto ch = r.sound.isNotEmpty() ? r.sound : juce::String ("pad");
        pattern ("Chords " + r.chords.front().name, len);
        notesFor (ch, chordNotes (r, len));
        if (! byName)
            keyAct();
        finish ("roll");
        out.say = (byName ? juce::String ("The chords ") : "A progression in " + r.keyName() + ": ") + chordNames() + ", over " + juce::String (len / 16) + (len > 16 ? " bars on " : " bar on ") + soundName (model::findSound (ch)) + ", " + where
                + ". Press Space to hear it, then drag notes in the piano roll to try variations.";
        return out;
    }
    if (wantBass)
    {
        const auto ch = channelFor (r, "bass");
        pattern ("Bass " + model::noteNames()[static_cast<size_t> (r.key)], len);
        notesFor (ch, bassNotes (r, len));
        finish ("roll");
        out.say = "A bass line in " + r.keyName() + ", under the chords " + chordNames() + ", " + where + ". Press Space to hear it. Try \"a simple bass line\" or \"a rolling bass line\" for another feel.";
        return out;
    }
    const auto ch = channelFor (r, "lead");
    const int mlen = r.into ? curLen : r.bars > 0 ? r.bars * 16 : 32;
    pattern ("Melody idea", mlen);
    notesFor (ch, melodyNotes (r, mlen, rnd));
    keyAct();
    finish ("roll");
    out.say = "A short melody in " + r.keyName() + " on " + soundName (model::findSound (ch)) + ", " + where + ". It's random within the scale, so ask again for another take, then keep the bits you like.";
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
std::optional<LocalReply> understand (const juce::String& text, const juce::var& S, juce::Random& rnd, bool loose)
{
    if (auto a = usualTempo (text.toLowerCase()))
        return a;
    if (auto a = answerFor (text, S))
        return a;
    if (isQuestion (text))
        return tour (text);
    const auto maker = [&] (const juce::String& part) { return make (part, S, rnd, false); };
    // several parts asked for in one go ("a beat with chords and a bass line", "chords Am, F, C, G"): one piece
    const auto t = text.toLowerCase();
    const int parts = (has (t, beatWord) ? 1 : 0) + (has (t, chordWord) ? 1 : 0) + (has (t, L"\\bbass ?lines?\\b|\\b(with|and|a|some|,) ?bass\\b") ? 1 : 0) + (has (t, melodyWord) ? 1 : 0);
    const bool other = has (t, L"\\b(add|turn|mute|solo|pan|tempo|key|open|play|then|called|swap|tune|set)\\b.*\\b(and|then)\\b|\\b(and|then)\\b.*\\b(add|turn|mute|solo|pan|set|open|play|swap|tune|make|tempo)\\b");
    if ((parts > 1 && ! other) || ! chordsNamed (text, Request()).empty())
        if (auto m = maker (text))
            return m;
    if (auto c = commandFor (text, S, maker))
        return c;
    return loose ? make (text, S, rnd, true) : std::nullopt;
}

LocalReply localCore (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    const auto text = cleaned (q);
    const auto again = respelled (text, S); // (misspelt, perhaps)
    const auto style = [] (const juce::String& t)
    {
        const auto l = t.toLowerCase();
        return std::any_of (genres().begin(), genres().end(), [&l] (auto& g) { return has (l, g.re); });
    };
    if (again != text && style (again) && ! style (text)) // "a tecno beat" is a beat either way, but of which kind?
        if (auto r = understand (again, S, rnd, true))
            return *r;
    for (bool loose : { false, true })
        for (auto& t : { text, again })
            if (auto r = understand (t, S, rnd, loose))
                return *r;
    for (auto& t : { text, again })
        if (auto r = tour (t))
            return *r;
    return { juce::String (juce::CharPointer_UTF8 ("I didn't understand that one. I'm the built-in helper: I know a lot of phrases, but I'm not an AI model (you can connect one in Settings, Assistant). "
                                                   "Say \xe2\x80\x9chelp\xe2\x80\x9d for everything I can do, or try \xe2\x80\x9cmake a drill beat\xe2\x80\x9d, \xe2\x80\x9c" "add a real violin\xe2\x80\x9d, "
                                                   "\xe2\x80\x9cthe bass is too loud\xe2\x80\x9d, \xe2\x80\x9csnare on 2 and 4\xe2\x80\x9d or \xe2\x80\x9cwhere is the mixer?\xe2\x80\x9d")),
             {} };
}
// the tutorial: "teach me to make a drill beat", "tutorial", "stop the tutorial"
std::optional<LocalReply> lesson (const juce::String& q)
{
    static bool asked = false; // it asked which genre: a bare name is the answer (message thread only)
    const auto t = q.toLowerCase().trim();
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
    const bool part = has (t.replace ("drum and bass", " ").replace ("drum & bass", " ").replace ("drum n bass", " "), L"\\b(drums?|bass ?lines?|melod(y|ies)|chords?|808s?|hats?|kicks?|snares?|louder|longer|shorter|faster|slower|export|save|record|open|import|share|send|sound|vocals?|mix|master)\\b");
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

} // namespace

LocalReply local (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    if (auto l = lesson (q))
        return *l;
    if (auto b = battle (q))
        return *b;
    static juce::String lastWritten; // (message thread only)
    auto asked = q;
    if (lastWritten.isNotEmpty() && has (cleaned (q).toLowerCase(), L"^(try again|again|another( one| take| version)?|one more( time)?|something else|a different one|different|redo it|do it again|next)$"))
        asked = lastWritten;
    auto r = localCore (asked, S, rnd);
    for (auto& a : r.actions)
        if (const auto what = js::get (a, "do").toString(); what == "newPattern" || what == "notes")
            lastWritten = asked;
    // a named artist or song: say what this is instead ("add it to the song" names none)
    if (researchCue (q) && has (q.toLowerCase(), L"\\b(style of|in the style|inspired|inspiration|sounds? like|vibe of|similar to|remix of|type beat|(beat|drums?|bass|chords?|melody|groove|something|vibe|style) like)\\b")
        && ! r.actions.isEmpty())
        r.say = "I can't look up artists and songs without an AI provider (Settings, Assistant), so here's a take of my own. " + r.say;
    return r;
}
} // namespace bb::assistant
