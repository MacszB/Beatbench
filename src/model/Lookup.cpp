#include "model/Lookup.h"
#include "model/PatternMix.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <map>

namespace bb::model
{
namespace
{
juce::String norm (const juce::var& v) { return SoundCatalog::norm (js::isNullish (v) ? juce::String() : v.toString()); }

juce::var findIn (const juce::var& list, const juce::var& x, bool byType)
{
    auto* a = list.getArray();
    if (a == nullptr)
        return {};
    const auto n = norm (x);
    const auto xs = js::isNullish (x) ? juce::String() : x.toString();
    for (auto& c : *a)
        if (js::get (c, "id").toString() == xs)
            return c;
    for (auto& c : *a)
        if (norm (js::get (c, "name")) == n)
            return c;
    if (byType)
        for (auto& c : *a)
            if (norm (js::get (c, "type")) == n)
                return c;
    if (n.isNotEmpty())
        for (auto& c : *a)
            if (norm (js::get (c, "name")).contains (n))
                return c;
    return {};
}
} // namespace

juce::var findCh (const juce::var& S, const juce::var& x) { return findIn (js::get (S, "channels"), x, true); }
juce::var findPat (const juce::var& S, const juce::var& x) { return findIn (js::get (S, "patterns"), x, false); }

juce::String findSound (const juce::var& q, const SoundCatalog& sounds)
{
    if (js::isNullish (q))
        return {};
    const auto s = q.toString().trim();
    if (sounds.contains (s))
        return s;
    if (sounds.contains (s.toLowerCase()))
        return s.toLowerCase();
    const auto r = sounds.search (s, 1);
    return r.empty() ? juce::String() : r.front()->id;
}

const std::vector<juce::String>& noteNames()
{
    static const std::vector<juce::String> n { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n;
}

namespace
{
std::optional<int> letter (juce::juce_wchar c)
{
    static const std::map<juce::juce_wchar, int> m { { 'C', 0 }, { 'D', 2 }, { 'E', 4 }, { 'F', 5 }, { 'G', 7 }, { 'A', 9 }, { 'B', 11 } };
    const auto it = m.find (juce::CharacterFunctions::toUpperCase (c));
    return it == m.end() ? std::nullopt : std::optional<int> (it->second);
}
int accidental (juce::juce_wchar c) { return c == '#' || c == 0x266F ? 1 : c == 'b' || c == 0x266D ? -1 : 0; }
} // namespace

std::optional<int> parseNote (const juce::var& x)
{
    if (x.isInt() || x.isInt64() || x.isDouble())
    {
        const double v = static_cast<double> (x);
        return std::isfinite (v) ? std::optional<int> (static_cast<int> (std::lround (v))) : std::nullopt;
    }
    const auto s = x.toString().trim();
    if (s.isEmpty())
        return std::nullopt;
    if (s.containsOnly ("-0123456789") && s.trimCharactersAtStart ("-").isNotEmpty() && s.lastIndexOfChar ('-') <= 0)
        return s.getIntValue();
    // ^([A-Ga-g])([#b♯♭]?)(-?\d)$
    const auto l = letter (s[0]);
    if (! l)
        return std::nullopt;
    int i = 1, n = *l;
    if (i < s.length() && accidental (s[i]) != 0)
        n += accidental (s[i++]);
    const auto oct = s.substring (i);
    if (! (oct.length() == 1 && juce::CharacterFunctions::isDigit (oct[0])) && ! (oct.length() == 2 && oct[0] == '-' && juce::CharacterFunctions::isDigit (oct[1])))
        return std::nullopt;
    return n + (oct.getIntValue() + 1) * 12;
}

std::optional<int> keyIndex (const juce::var& k)
{
    // ^([A-Ga-g])([#b♯♭]?)
    const auto s = js::isNullish (k) ? juce::String() : k.toString().trim();
    const auto l = s.isEmpty() ? std::nullopt : letter (s[0]);
    if (! l)
        return std::nullopt;
    const int n = *l + (s.length() > 1 ? accidental (s[1]) : 0);
    return (n + 12) % 12;
}

juce::String sciName (int m)
{
    return noteNames()[static_cast<size_t> (((m % 12) + 12) % 12)] + juce::String (static_cast<int> (std::floor (m / 12.0)) - 1);
}

const std::vector<int>* scaleSteps (const juce::String& scale)
{
    static const std::map<juce::String, std::vector<int>> s { { "major", { 0, 2, 4, 5, 7, 9, 11 } }, { "minor", { 0, 2, 3, 5, 7, 8, 10 } },
                                                             { "dorian", { 0, 2, 3, 5, 7, 9, 10 } }, { "phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
                                                             { "mixolydian", { 0, 2, 4, 5, 7, 9, 10 } }, { "harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } },
                                                             { "major pentatonic", { 0, 2, 4, 7, 9 } }, { "minor pentatonic", { 0, 3, 5, 7, 10 } } };
    const auto it = s.find (scale);
    return it == s.end() ? nullptr : &it->second;
}

const std::vector<juce::String>& scaleNames()
{
    static const std::vector<juce::String> n { "major", "minor", "dorian", "phrygian", "mixolydian", "harmonic minor", "major pentatonic", "minor pentatonic" };
    return n;
}

std::array<int, 3> triad (const juce::String& scale, int d)
{
    const auto* p = scaleSteps (scale);
    const auto& sc = p != nullptr && p->size() == 7 ? *p : *scaleSteps ("minor");
    std::array<int, 3> r {};
    for (int k = 0; k < 3; ++k)
    {
        const int o = k * 2;
        r[static_cast<size_t> (k)] = sc[static_cast<size_t> ((d + o) % 7)] + (d + o >= 7 ? 12 : 0) + (d >= 7 ? 12 : 0);
    }
    return r;
}

const juce::StringArray& autoKeys()
{
    static const juce::StringArray k { "vol", "pan", "tone", "rev", "dly", "drv", "wid", "eq0", "eq1", "eq2" };
    return k;
}

juce::String paramName (const juce::String& k)
{
    static const std::map<juce::String, juce::String> n { { "vol", "Volume" }, { "pan", "Pan" }, { "tone", "Tone" }, { "rev", "Reverb send" }, { "dly", "Delay send" },
                                                          { "drv", "Drive" }, { "wid", "Width" }, { "eq0", "Low EQ" }, { "eq1", "Mid EQ" }, { "eq2", "High EQ" },
                                                          { "tune", "Tune" }, { "att", "Attack" }, { "rel", "Release" }, { "master", "Master volume" },
                                                          { "mwid", "Master width" }, { "ascamt", "Sidechain depth" } };
    const auto it = n.find (k);
    return it == n.end() ? k : it->second;
}

juce::String autoName (const juce::var& S, const juce::var& a)
{
    const auto ch = js::get (a, "ch").toString(), k = js::get (a, "k").toString();
    if (k.startsWith ("plug:"))
    {
        // a VST3 parameter: named when the lane was made (the plug-in knows its names, the project doesn't)
        const auto who = stripName (S, ch);
        return (who.isNotEmpty() ? who : juce::String ("?")) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "))
             + js::get (a, "name").toString();
    }
    if (ch == "g")
        return k == "master" ? juce::String ("Master") + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "Volume" : paramName (k);
    const auto c = chan (S, ch);
    return (js::truthy (c) ? js::get (c, "name").toString() : juce::String ("?")) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + paramName (k);
}

void setDuck (juce::var& ch, const juce::String& src, std::optional<double> amt, std::optional<double> rel)
{
    if (src.isEmpty())
    {
        js::set (ch, "duck", juce::var());
        return;
    }
    const auto old = js::get (ch, "duck");
    auto d = js::object();
    js::set (d, "src", src);
    js::set (d, "amt", amt ? *amt : js::isNullish (js::get (old, "amt")) ? .7 : js::toNumber (old, "amt"));
    js::set (d, "rel", rel ? *rel : js::isNullish (js::get (old, "rel")) ? .22 : js::toNumber (old, "rel"));
    js::set (ch, "duck", d);
}
juce::String whySilent (const juce::var& S, const juce::String& channel)
{
    const auto c = chan (S, channel);
    if (! c.isObject() || js::get (c, "type").toString() == "vocal") // (takes are in the song on their own)
        return {};
    const auto name = js::get (c, "name").toString();
    if (js::truthy (js::get (c, "mute")))
        return name + " is muted, so you won't hear this";
    if (! js::truthy (js::get (c, "solo")))
        if (const auto* all = js::get (S, "channels").getArray())
            for (auto& o : *all)
                if (js::truthy (js::get (o, "solo")))
                    return js::get (o, "name").toString() + " is soloed, so you won't hear " + name;
    const auto plays = [&channel] (const juce::var& p)
    {
        const auto d = js::get (js::get (p, "data"), channel);
        if (js::get (d, "notes").size() > 0)
            return true;
        if (const auto* steps = js::get (d, "steps").getArray())
            for (auto& s : *steps)
                if (js::truthy (s))
                    return true;
        return false;
    };
    const auto* pats = js::get (S, "patterns").getArray();
    if (pats == nullptr)
        return {};
    const bool anywhere = std::any_of (pats->begin(), pats->end(), plays);
    if (! anywhere)
        return name + " has no notes yet, so you won't hear this";
    if (js::get (S, "mode").toString() != "song")
        return plays (curPat (S)) ? juce::String() : name + " plays nothing in this pattern, so you won't hear this";
    const auto tracks = js::get (S, "tracks");
    bool silentTrack = false;
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            if (clipOk (S, k) && plays (pat (S, js::get (k, "p"))))
            {
                const auto t = static_cast<int> (js::toNumber (k, "t"));
                if (! js::truthy (js::get (tracks[t], "mute")))
                    return {};
                silentTrack = true;
            }
    return name + (silentTrack ? " is only on muted playlist tracks, so you won't hear this" : " isn't in the playlist, so you won't hear this. Drag one of its patterns in");
}
} // namespace bb::model
