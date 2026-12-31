#include "vocals/Perform.h"

#include <algorithm>
#include <cmath>

namespace bb::voice
{
namespace
{
bool isVowel (juce::juce_wchar c)
{
    static const juce::String all (juce::CharPointer_UTF8 ("əɪiɛæɑʌOIAɔuɜʊYWᵊᵻɐaeoɨ"));
    return all.containsChar (c);
}

// the same choice every time for the same words
double chance (juce::int64 seed, int a, int b)
{
    auto x = static_cast<juce::uint64> (seed) * 0x9e3779b97f4a7c15ull + static_cast<juce::uint64> (a) * 0xbf58476d1ce4e5b9ull + static_cast<juce::uint64> (b) * 0x94d049bb133111ebull;
    x ^= x >> 31;
    x *= 0xd6e8feb86659fd93ull;
    x ^= x >> 32;
    return static_cast<double> (x % 100000) / 100000;
}

// how strong a place in the bar is
double strength (int step, int beat)
{
    const int bar = beat * 4;
    return step % bar == 0 ? 1 : step % (bar / 2) == 0 ? .85 : step % beat == 0 ? .7 : beat == 4 && step % 2 == 0 ? .35 : beat == 3 ? .2 : 0;
}
} // namespace

double stepTime (int step, int beat, double bpm, double swing)
{
    const double one = 60 / bpm / beat;
    return step * one + (beat == 4 && step % 2 != 0 ? swing * .5 * one : 0);
}

std::vector<Syllable> syllablesOf (const Spoken& s)
{
    struct Sound { juce::juce_wchar c; double a, b; };
    std::vector<Sound> all;
    double t = s.lengths.empty() ? 0 : s.lengths[0];
    size_t i = 1;
    for (auto c = s.sounds.getCharPointer(); ! c.isEmpty() && i < s.lengths.size(); ++c, ++i)
    {
        all.push_back ({ *c, t, t + s.lengths[i] });
        t += s.lengths[i];
    }
    std::vector<Syllable> out;
    static const juce::String pauses (juce::CharPointer_UTF8 (".,!?;:—…"));
    static const juce::String hums (juce::CharPointer_UTF8 ("mnlɹwjŋrɾ"));
    bool hum = false;
    double stress = 0, first = -1; // (the first consonant since the last word or vowel)
    bool word = true;              // (at the beginning of one)
    for (size_t k = 0; k < all.size(); ++k)
    {
        const auto [c, a, b] = all[k];
        if (c == 0x2c8 || c == 0x2cc)
        {
            stress = c == 0x2c8 ? 1 : .5;
            if (first < 0)
            {
                first = a;
                hum = k + 1 < all.size() && (hums.containsChar (all[k + 1].c) || isVowel (all[k + 1].c));
            }
        }
        else if (c == ' ' || pauses.containsChar (c))
        {
            if (! out.empty())
            {
                if (first >= 0 && ! word) // (consonants after the last vowel)
                    out.back().to = a;
                out.back().wordEnd = true;
                if (c != ' ')
                    out.back().pause = c == ',' || c == ':' || c == ';' ? .5 : 1;
            }
            first = -1;
            word = true;
        }
        else if (isVowel (c))
        {
            const auto before = k > 0 ? all[k - 1].c : 0;
            const bool same = ! out.empty() && k > 0 && ((c == 0x28a || c == 0x26a) && (before == 'a' || before == 0x254) && stress == 0); // ("aʊ", "aɪ", "ɔɪ")
            if (same)
            {
                out.back().vowelEnd = out.back().to = b;
                continue;
            }
            Syllable y;
            y.from = first >= 0 ? first : a;
            y.vowel = a;
            y.vowelEnd = y.to = b;
            y.stress = stress;
            y.hummed = first < 0 || hum;
            // (consonants between two vowels of a word belong to the second one)
            if (! out.empty() && ! word)
                out.back().to = y.from;
            out.push_back (y);
            stress = 0;
            first = -1;
            word = false;
        }
        else if (c == 0x2d0) // "ː"
        {
            if (! out.empty())
                out.back().vowelEnd = out.back().to = b;
        }
        else if (first < 0)
        {
            first = a;
            hum = hums.containsChar (c);
            if (! word && ! out.empty())
                out.back().to = b;
        }
        else if (! word && ! out.empty())
            out.back().to = b;
    }
    if (! out.empty())
    {
        out.back().wordEnd = true;
        out.back().pause = 1;
    }
    return out;
}

Performance perform (const std::vector<Syllable>& s, const Feel& feel, double bpm, int key, bool minor, double usual, const std::vector<double>& tone, int take)
{
    Performance p;
    const int n = static_cast<int> (s.size());
    if (n == 0)
        return p;
    bpm = std::clamp (bpm, 40.0, 240.0);
    juce::int64 seed = 17 + take * 7919;
    for (auto& x : s)
        seed = seed * 31 + juce::roundToInt (x.stress * 2) + (x.wordEnd ? 4 : 0) + (x.pause > 0 ? 8 : 0);
    const double sing = std::clamp (feel.melodic, 0.0, 1.0);
    // triplets, as trap often has: every third take there
    const int beat = p.stepsInBeat = feel.halfTime && feel.swing < .05 && bpm >= 110 && bpm <= 175 && take % 3 == 2 ? 3 : 4;
    const auto when = [&] (int step) { return stepTime (step, beat, bpm, feel.swing); };

    // --- the rhythm: close to how it is spoken, stressed syllables on strong places, the ends of lines on a beat
    const double wild = take == 0 ? .12 : .4;
    const double slower = 1 + .3 * sing;
    const int most = beat * 8; // (two bars between two syllables, at the slowest)
    std::vector<std::vector<double>> cost (static_cast<size_t> (n));
    std::vector<std::vector<int>> back (static_cast<size_t> (n));
    std::vector<double> natural (static_cast<size_t> (n), .25);
    double whole = 0;
    for (int i = 0; i + 1 < n; ++i)
    {
        const auto& a = s[static_cast<size_t> (i)];
        natural[static_cast<size_t> (i)] = std::max (.08, s[static_cast<size_t> (i + 1)].vowel - a.vowel) * (a.pause > 0 ? 1.0 : slower);
        whole += natural[static_cast<size_t> (i)];
    }
    const int steps = std::min (4000, static_cast<int> (std::ceil (whole * 1.8 / when (beat) * beat)) + most);
    for (int i = 0; i < n; ++i)
    {
        const auto& y = s[static_cast<size_t> (i)];
        auto& c = cost[static_cast<size_t> (i)];
        auto& b = back[static_cast<size_t> (i)];
        c.assign (static_cast<size_t> (steps), 1e9);
        b.assign (static_cast<size_t> (steps), -1);
        for (int k = 0; k < steps; ++k)
        {
            if (i == 0)
            {
                c[static_cast<size_t> (k)] = k == 0 ? 0 : 1e9; // (it starts where it is put)
                break;
            }
            const auto& last = s[static_cast<size_t> (i - 1)];
            double best = 1e9;
            for (int d = 1; d <= std::min (k, most); ++d)
            {
                const double so = cost[static_cast<size_t> (i - 1)][static_cast<size_t> (k - d)];
                if (so >= 1e9)
                    continue;
                const double gap = when (k) - when (k - d);
                // the consonants between them need their time
                const double least = .055 + (y.vowel - last.vowelEnd) * (last.pause > 0 ? .3 : .6);
                const double off = std::log2 (gap / natural[static_cast<size_t> (i - 1)]);
                const double here = so + (last.pause > 0 ? .5 : off > 0 ? 2.2 : 1.6) * off * off + (gap < least ? 6 * (least - gap) / least + 1 : 0) + wild * chance (seed, i, d * 64 + k % (beat * 4));
                if (here < best)
                {
                    best = here;
                    b[static_cast<size_t> (k)] = d;
                }
            }
            if (best >= 1e9)
                continue;
            const double strong = strength (k, beat);
            best += y.stress >= 1 ? 1.1 * (1 - strong) : y.stress > 0 ? .25 * (1 - strong) : .4 * strong;
            if (y.pause > 0)
                best += .55 * (1 - strong);
            if (last.pause > 0) // (a new line)
                best += .35 * (1 - strong);
            c[static_cast<size_t> (k)] = best;
        }
    }
    std::vector<int> at (static_cast<size_t> (n), 0);
    auto& ends = cost.back();
    at.back() = static_cast<int> (std::min_element (ends.begin(), ends.end()) - ends.begin());
    for (int i = n - 1; i > 0; --i)
        at[static_cast<size_t> (i - 1)] = at[static_cast<size_t> (i)] - std::max (1, back[static_cast<size_t> (i)][static_cast<size_t> (at[static_cast<size_t> (i)])]);

    // --- the notes: near how it was said, on what the song plays, home at the ends of lines
    static constexpr int scales[2][7] { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } };
    static constexpr int five[2][5] { { 0, 2, 4, 7, 9 }, { 0, 3, 5, 7, 10 } };
    const auto in = [key] (const auto& list, int note) { return std::find (std::begin (list), std::end (list), ((note - key) % 12 + 12) % 12) != std::end (list); };
    const double most12 = *std::max_element (feel.notes.begin(), feel.notes.end());
    const double centre = usual + 1 + 2.5 * sing + feel.energy;
    const int low = static_cast<int> (std::floor (centre - (sing > .5 ? 6 : 4))), count = sing > .5 ? 14 : 9;
    // (speech sinks towards the end of a sentence: that is what sounds read aloud. A line gets a shape of its own instead)
    std::vector<double> line (static_cast<size_t> (n), 0.0);
    for (int a = 0, which = 0; a < n; ++which)
    {
        int e = a;
        while (e + 1 < n && s[static_cast<size_t> (e)].pause <= 0)
            ++e;
        const int shape = static_cast<int> (chance (seed + 11, which, take) * 4) % 4;
        double mx = 0, my = 0, xy = 0, xx = 0;
        const auto toneAt = [&tone] (int i) { return i < static_cast<int> (tone.size()) ? std::clamp (tone[static_cast<size_t> (i)], -7.0, 7.0) : 0.0; };
        const double size = e - a + 1;
        for (int i = a; i <= e; ++i)
        {
            mx += i / size;
            my += toneAt (i) / size;
        }
        for (int i = a; i <= e; ++i)
        {
            xy += (i - mx) * (toneAt (i) - my);
            xx += (i - mx) * (i - mx);
        }
        const double slope = xx > 0 ? xy / xx : 0;
        for (int i = a; i <= e; ++i)
        {
            const double x = e > a ? static_cast<double> (i - a) / (e - a) : 0;
            const double own = shape == 0 ? std::sin (x * 3.14159) * 3 - 1.5 : shape == 1 ? x * 4 - 2 : shape == 2 ? std::cos (x * 2 * 3.14159) * 1.8 : ((i - a) % 2 == 0 ? 1.5 : -1.5);
            line[static_cast<size_t> (i)] = own * (.5 + .7 * sing) + (toneAt (i) - my - slope * (i - mx)) * .7;
        }
        a = e + 1;
    }
    std::vector<std::vector<double>> value (static_cast<size_t> (n), std::vector<double> (static_cast<size_t> (count), 1e9));
    std::vector<std::vector<int>> from (static_cast<size_t> (n), std::vector<int> (static_cast<size_t> (count), 0));
    for (int i = 0; i < n; ++i)
    {
        const auto& y = s[static_cast<size_t> (i)];
        const bool home = y.pause > 0;
        const double want = centre + (home && y.pause >= 1 ? -1.5 : line[static_cast<size_t> (i)] + (y.stress - .4) * 1.5);
        for (int j = 0; j < count; ++j)
        {
            const int note = low + j;
            if (! in (scales[minor ? 1 : 0], note))
                continue;
            const auto pc = static_cast<size_t> ((note % 12 + 12) % 12);
            const double used = most12 > 0 ? feel.notes[pc] / most12 : .5;
            const int above = ((note - key) % 12 + 12) % 12;
            const bool chord = above == 0 || above == 7 || above == (minor ? 3 : 4);
            double own = .16 * std::abs (note - want) + .5 * (1 - used) + (in (five[minor ? 1 : 0], note) ? 0 : .5) + (home ? (above == 0 ? 0 : chord ? .25 : 1.2) : 0) + wild * 1.2 * chance (seed + 5, i, note);
            double best = i == 0 ? 0 : 1e9;
            for (int q = 0; i > 0 && q < count; ++q)
                if (const double so = value[static_cast<size_t> (i - 1)][static_cast<size_t> (q)]; so < 1e9)
                {
                    const int leap = std::abs (q - j);
                    const double move = leap == 0 ? .1 + .25 * sing : leap <= 4 ? .05 * leap : .2 * leap;
                    if (so + move < best)
                    {
                        best = so + move;
                        from[static_cast<size_t> (i)][static_cast<size_t> (j)] = q;
                    }
                }
            value[static_cast<size_t> (i)][static_cast<size_t> (j)] = own + best;
        }
    }
    std::vector<int> tune (static_cast<size_t> (n), 0);
    tune.back() = static_cast<int> (std::min_element (value.back().begin(), value.back().end()) - value.back().begin());
    for (int i = n - 1; i > 0; --i)
        tune[static_cast<size_t> (i - 1)] = from[static_cast<size_t> (i)][static_cast<size_t> (tune[static_cast<size_t> (i)])];

    // --- when every sound comes: the consonants about as fast as they were said, the vowels as long as there is room
    const double lead = std::min (.075, s[0].vowel - s[0].from); // (its first consonants fit in there, quicker)
    double now = 0; // (of the result)
    p.walk.emplace_back (0.0, s[0].from);
    for (int i = 0; i < n; ++i)
    {
        const auto& y = s[static_cast<size_t> (i)];
        const bool last = i + 1 == n;
        Performance::Sung g;
        g.step = at[static_cast<size_t> (i)];
        g.start = now;
        g.vowel = lead + when (g.step);
        g.note = low + tune[static_cast<size_t> (i)];
        g.gain = (.86 + .2 * y.stress) * (strength (g.step, beat) >= .7 ? 1.08 : 1);
        g.last = y.pause > 0;
        const double vowel = y.vowelEnd - y.vowel, after = y.to - y.vowelEnd;
        const double onset = last ? 0 : s[static_cast<size_t> (i + 1)].vowel - s[static_cast<size_t> (i + 1)].from;
        // (a line's last syllable without another one after it: held until the next beat or so)
        const double beatLong = 60 / bpm;
        const double room = last ? std::max (vowel + after, (sing > .5 ? 2 : 1) * beatLong * (beatLong < .35 ? 2 : 1)) : lead + when (at[static_cast<size_t> (i + 1)]) - g.vowel;
        const double all = vowel + after + onset, squeeze = std::clamp (room / all, .6, 1.0);
        double tail = after * squeeze, head = onset * squeeze;
        // how long it is held: sung ones fill the room, spoken ones leave a little air after a word
        const double fill = room - tail - head;
        double hold = std::max (.04, fill);
        if (y.wordEnd)
        {
            const double longest = std::max (vowel * (y.pause > 0 ? 1.5 : 1.25), (y.pause > 0 ? .22 : .12) + (y.pause > 0 ? 1.0 : .5) * sing);
            hold = std::max (.04, std::min (fill, longest));
        }
        if (hold + tail + head > room) // (very tight: everything shorter)
        {
            const double k = room / (hold + tail + head);
            hold *= k;
            tail *= k;
            head *= k;
        }
        g.vowelEnd = g.vowel + hold;
        g.end = g.vowelEnd + tail;
        p.walk.emplace_back (g.vowel, y.vowel);
        // the vowel's beginning and end as they were; its middle makes up the difference
        if (hold > vowel)
        {
            const double edge = std::min (.045, vowel * .3);
            p.walk.emplace_back (g.vowel + edge, y.vowel + edge);
            p.walk.emplace_back (g.vowelEnd - edge, y.vowelEnd - edge);
        }
        p.walk.emplace_back (g.vowelEnd, y.vowelEnd);
        p.walk.emplace_back (g.end, y.to);
        now = g.end;
        if (! last)
        {
            const auto& next = s[static_cast<size_t> (i + 1)];
            const double begins = lead + when (at[static_cast<size_t> (i + 1)]) - head;
            if (begins - g.end > .03)
                p.rests.emplace_back (g.end, begins);
            if (begins > g.end + 1e-6)
                p.walk.emplace_back (begins, next.from);
            now = std::max (g.end, begins);
        }
        p.sung.push_back (g);
    }
    p.seconds = now;
    return p;
}
} // namespace bb::voice
