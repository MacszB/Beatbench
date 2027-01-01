#include "graph/Beats.h"

#include "graph/Compose.h"

#include <algorithm>
#include <cmath>

namespace bb::graph
{
namespace
{
juce::String number (double v)
{
    return std::abs (v - std::round (v)) < 1e-9 ? juce::String (static_cast<int> (std::round (v))) : juce::String (v, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

// where the hits are, over the shortest stretch that repeats
struct Hits
{
    std::vector<int> at;
    int period = 16;
};
Hits hitsIn (juce::String steps)
{
    // (soft ones are left out when there are firm ones: every hit makes the equation longer)
    const auto firm = [] (juce::juce_wchar c) { return c == 'x' || c == 'X' || c == 'o' || (c >= '5' && c <= '9'); };
    bool any = false;
    for (int i = 0; i < steps.length(); ++i)
        any = any || firm (steps[i]);
    Hits h;
    std::vector<bool> on;
    for (int i = 0; i < steps.length(); ++i)
        on.push_back (any ? firm (steps[i]) : steps[i] != '-');
    while (on.size() < 16)
        on.insert (on.end(), on.begin(), on.end());
    while (on.size() >= 2 && on.size() % 2 == 0 && std::equal (on.begin(), on.begin() + static_cast<std::ptrdiff_t> (on.size() / 2), on.begin() + static_cast<std::ptrdiff_t> (on.size() / 2)))
        on.resize (on.size() / 2);
    h.period = static_cast<int> (on.size());
    for (int i = 0; i < h.period; ++i)
        if (on[static_cast<size_t> (i)])
            h.at.push_back (i);
    return h;
}

// the time since the last hit, and how many beats 1 of it is
struct Since { juce::String text; double beats = 1; };
Since since (const Hits& h)
{
    if (h.at.empty())
        return {};
    const int first = h.at.front();
    if (h.at.size() == 1 && first == 0)
        switch (h.period)
        {
            case 1: return { "{4x}", .25 };
            case 2: return { "{2x}", .5 };
            case 4: return { "{x}", 1 };
            default: return { "mod(x, " + number (h.period / 4.0) + ")", 1 };
        }
    juce::StringArray a;
    for (const int i : h.at)
        a.add (number (i / 4.0));
    return { "since(" + (h.period == 4 ? juce::String ("{x}") : h.period < 4 ? "mod(x, " + number (h.period / 4.0) + ")" : "mod(x, " + number (h.period / 4.0) + ")") + ", " + a.joinIntoString (", ") + ")", 1 };
}
// it falls away, so fast a beat
juce::String fall (double rate, const Since& s)
{
    const auto r = number (std::round (rate * s.beats * 10) / 10);
    return "e^(-" + r + (s.text.startsWithChar ('{') ? "" : " ") + s.text + ")";
}
int pickOne (const std::vector<int>& v, juce::Random& rnd) { return v[static_cast<size_t> (rnd.nextInt (static_cast<int> (v.size())))]; }
juce::String listOf (const std::vector<int>& v)
{
    juce::StringArray a;
    for (const int i : v)
        a.add (juce::String (i));
    return a.joinIntoString (", ");
}
} // namespace

juce::String sinceHit (const juce::String& steps) { return since (hitsIn (steps)).text; }

std::vector<Line> drumLines (const BeatPlan& p, size_t most, juce::Random& rnd)
{
    std::vector<Line> out;
    static const juce::StringArray order { "kick", "snare", "clap", "hat", "openhat", "cowbell", "rim", "shaker", "tom", "ride", "crash" };
    for (auto& role : order)
    {
        const auto it = std::find_if (p.drums.begin(), p.drums.end(), [&role] (auto& d) { return d.first == role; });
        if (it == p.drums.end() || out.size() >= most)
            continue;
        const auto h = hitsIn (it->second);
        const auto s = since (h);
        if (s.text.isEmpty())
            continue;
        const bool sixteenths = h.period == 1, eighths = h.period == 2 && h.at.front() == 0;
        if (role == "kick")
        {
            const int drop = p.hard > .6 ? 42 : p.hard < .2 ? 30 : pickOne ({ 36, 40, 38 }, rnd);
            out.push_back ({ "Kick", juce::String (drop) + fall (p.hard > .6 ? 14 : 18, s) + " - 14", h.period == 4 && h.at.size() == 1 && p.hard > .4 ? "1 - {x}^" + juce::String (p.hard > .6 ? 3 : 2) : fall (p.deep ? 5 : p.hard < .2 ? 4 : 3, s),
                             Sound::sine, p.hard > .4 ? .55 : .72, std::min (.7, p.hard * .9), false, true });
        }
        else if (role == "snare")
            out.push_back ({ "Snare", juce::String (pickOne ({ 7, 8, 9 }, rnd)), fall (p.hard < .2 ? 11 : 7, s), Sound::noise, p.hard < .2 ? .6 : .78, p.hard * .4, false, true });
        else if (role == "clap")
            out.push_back ({ "Clap", juce::String (pickOne ({ 10, 11, 12 }, rnd)), fall (9, s), Sound::noise, .75, p.hard * .2, false, true });
        else if (role == "hat")
        {
            auto loud = fall (24, s);
            if (p.deep && p.hard > .25 && (eighths || sixteenths)) // (rolls)
                loud = "0.8e^(-6{" + juce::String (eighths ? "2x" : "4x") + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 pick(x, ")) + listOf (rnd.nextBool() ? std::vector<int> { 1, 1, 1, 2, 1, 3, 1, 2 } : std::vector<int> { 1, 2, 1, 1, 1, 1, 3, 4 }) + ")})";
            else if (eighths)
                loud += juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 pick(2x, 1, 0.5)"));
            else if (sixteenths)
                loud += juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 pick(4x, 0.9, 0.3, 0.6, 0.3)"));
            out.push_back ({ "Hats", juce::String (pickOne ({ 34, 36, 38 }, rnd)), loud, Sound::noise, .5, 0, false, true });
        }
        else if (role == "openhat")
            out.push_back ({ "Open hat", juce::String (pickOne ({ 33, 35 }, rnd)), fall (6, s), Sound::noise, .4, 0, false, true });
        else if (role == "cowbell")
            out.push_back ({ "Cowbell", "12 + pick(2x, 0, 0, 3, 0, 7, 0, 5, 3)", fall (9, s), Sound::cowbell, .42, p.hard * .4, true, true });
        else if (role == "rim")
            out.push_back ({ "Rim", "31 + 9" + fall (60, s), fall (24, s), Sound::triangle, .6, 0, false, true });
        else if (role == "shaker")
            out.push_back ({ "Shaker", "42", fall (20, s), Sound::noise, .34, 0, false, true });
        else if (role == "tom")
            out.push_back ({ "Tom", "14" + fall (9, s) + " - 4", fall (4, s), Sound::sine, .5, .1, false, true });
        else if (role == "ride")
            out.push_back ({ "Ride", "41", fall (6, s), Sound::noise, .28, 0, false, true });
        else if (role == "crash")
            out.push_back ({ "Crash", "28", fall (1.3, s), Sound::noise, .26, 0, false, true });
    }
    return out;
}

Sheet beat (const BeatPlan& p, const Tune& t, juce::Random& rnd, const std::vector<Line>& keep)
{
    Sheet s;
    s.title = p.title;
    s.bars = p.bars;
    s.madeFor = p.bpm;
    const size_t notes = 1 + 3 + (p.sevenths ? 1 : 0) + std::max<size_t> (1, keep.size());
    s.lines = drumLines (p, std::min<size_t> (5, mostLines - notes), rnd);

    auto roots = p.roots.empty() ? std::vector<int> { 0, -4, 3, -2 } : p.roots;
    for (auto& r : roots) // (around the key note, so that the bass is neither too high nor too low to hear)
        while (r > 5)
            r -= 12;
    while (roots.size() != 1 && roots.size() != 2 && roots.size() != 4)
        roots.size() > 4 ? roots.pop_back() : roots.push_back (roots.back());
    const int each = static_cast<int> (s.beats()) / static_cast<int> (roots.size());
    const auto chord = roots.size() == 1 ? juce::String (roots.front()) : "pick(x/" + juce::String (each) + ", " + listOf (roots) + ")";
    const auto held = hitsIn (juce::String ("x").paddedRight ('-', std::min (each, 4) * 4)); // (a note of a bar at most)

    // the bass
    {
        const auto r = p.bass.containsAnyOf ("xo123456789") ? since (hitsIn (p.bass)) : since (held);
        juce::String y = "-12 + " + chord;
        if (p.deep)
            y << " + 14" << fall (40, r);
        if (p.glide)
            y << " + 12max(0, mod(x, " << number (s.beats()) << ") - " << number (s.beats() - 1) << ")";
        s.lines.push_back ({ p.deep ? "808" : "Bass", y, fall (p.deep ? .9 : 2.2, r), p.bassSound, p.deep ? .52 : p.bassSound == Sound::saw ? .42 : .6, p.deep ? .2 + p.hard * .5 : p.hard * .3, false, true });
    }
    // the chords: the root, and what is stacked on it in the song's key
    {
        const int root = static_cast<int> (s.lines.size()) + 1;
        const bool stabs = p.chords.containsAnyOf ("xo123456789") && hitsIn (p.chords).at.size() > static_cast<size_t> (hitsIn (p.chords).period / 16);
        const auto r = stabs ? since (hitsIn (p.chords)) : Since {};
        const auto over = "x/" + juce::String (each);
        const auto loud = stabs ? fall (p.chordSound == Sound::triangle ? 1.6 : 2.4, r) : "min(1, 8{" + over + "}) (1 - 0.6{" + over + "})";
        const double v = stabs ? .3 : .22;
        const auto y = "y" + juce::String (root);
        s.lines.push_back ({ "Chord", "12 + " + chord, loud, p.chordSound, v, 0, true, true });
        s.lines.push_back ({ "Its third", y + " + 4", loud, p.chordSound, v * .9, 0, true, true });
        s.lines.push_back ({ "Its fifth", y + " + 7", loud, p.chordSound, v * .9, 0, true, true });
        if (p.sevenths)
            s.lines.push_back ({ "Its seventh", y + " + 10", loud, p.chordSound, v * .8, 0, true, true });
    }
    // and the melody over them
    if (! keep.empty())
        for (auto& l : keep)
        {
            if (s.lines.size() < mostLines)
                s.lines.push_back (l);
        }
    else
        for (auto l : compose ({ p.arpeggio ? Part::arpeggio : Part::melody, p.mood }, s, t, rnd))
        {
            l.name = p.arpeggio ? "Arpeggio" : "Melody";
            l.sound = p.leadSound;
            l.inKey = p.mood != "eastern"; // (there are chords under it)
            l.volume = p.leadSound == Sound::saw || p.leadSound == Sound::square ? .26 : .4;
            l.grit = p.leadSound == Sound::cowbell ? .25 : p.hard > .6 ? .2 : 0;
            s.lines.push_back (l);
        }
    return s;
}
} // namespace bb::graph
