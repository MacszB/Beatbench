#include "graph/Voices.h"

#include "model/JsValue.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace bb::graph
{
namespace
{
constexpr int per = 256; // looks this often in a beat
struct Hit
{
    int from = 0, to = 0; // [from, to)
    double pitch = 0;     // where it settles, in semitones over the key note
    double top = 0;       // how loud it gets, as heard
    bool steady = true;
    int length() const { return to - from; }
};

// how loud a level sounds: grit breaks a sound up, and holds it up while it fades
double heard (double level, double grit)
{
    if (grit <= 0)
        return level;
    const double drive = 1 + 30 * grit * grit;
    return std::tanh (drive * level * .5) / std::tanh (drive * .5) * (.25 + .75 * level);
}

double middleOf (std::vector<double> x)
{
    if (x.empty())
        return 0;
    std::nth_element (x.begin(), x.begin() + static_cast<std::ptrdiff_t> (x.size() / 2), x.end());
    return x[x.size() / 2];
}

// goes up and down like a tune (a riser goes one way, however much it shakes)
bool wanders (const std::vector<double>& h, const Hit& hit)
{
    constexpr int half = per / 4;
    double low = 1e9, high = -1e9; // since the last turn
    int way = 0, turns = 0;
    for (int i = hit.from + half; i + half < hit.to; i += 8)
    {
        double sum = 0;
        for (int k = i - half; k < i + half; ++k)
            sum += h[static_cast<size_t> (k)];
        const double y = sum / (2 * half);
        low = std::min (low, y);
        high = std::max (high, y);
        const int now = way >= 0 && y < high - 1.5 ? -1 : way <= 0 && y > low + 1.5 ? 1 : way;
        if (now != way)
        {
            turns += way != 0;
            way = now;
            low = high = y;
        }
    }
    return turns > 0;
}

struct Curve
{
    std::vector<double> h, v; // v: as heard
};

std::vector<Hit> hitsOf (const Score& s, int line, const Curve& c)
{
    const auto& l = s.sheet().lines[static_cast<size_t> (line)];
    const auto n = static_cast<int> (c.h.size());
    const auto on = [&] (int i) { return i >= 0 && i < n && ! std::isnan (c.h[static_cast<size_t> (i)]) && c.v[static_cast<size_t> (i)] > .01; };
    const auto h = [&] (int i) { return c.h[static_cast<size_t> (i)]; };
    const auto whole = [&]
    {
        int a = 0, b = n;
        while (a < n && ! on (a))
            ++a;
        while (b > a && ! on (b - 1))
            --b;
        return a < b ? std::vector<Hit> { Hit { a, b } } : std::vector<Hit>();
    };
    std::vector<Hit> out;
    if (l.sound == Sound::wave)
        out = whole();
    else
    {
        for (int i = 0; i < n; ++i)
        {
            if (! on (i))
                continue;
            bool fresh = ! on (i - 1);
            if (! fresh)
            {
                fresh = c.v[static_cast<size_t> (i)] > c.v[static_cast<size_t> (i - 1)] + .12;
                const double jump = std::abs (h (i) - h (i - 1)), before = on (i - 2) ? std::abs (h (i - 1) - h (i - 2)) : 0, after = on (i + 1) ? std::abs (h (i + 1) - h (i)) : 0;
                fresh = fresh || (jump > .6 && jump > 3 * std::max (before, after));
            }
            if (fresh)
                out.push_back ({ i, i + 1 });
            else
                out.back().to = i + 1;
        }
        if (static_cast<int> (out.size()) > s.sheet().bars * 64) // (a buzz, not notes)
            out = whole();
    }
    const bool tone = l.sound != Sound::noise && l.sound != Sound::wave;
    std::vector<Hit> all;
    for (auto& x : out)
        if (tone && x.length() > 2 * per && wanders (c.h, x))
        {
            // a long slide that is a tune: a row of notes
            for (auto& note : s.notes (line))
            {
                const int a = static_cast<int> (note.start * per / 4), b = a + static_cast<int> (note.length * per / 4);
                if (a >= x.from - per / 8 && b <= x.to + per / 8)
                    all.push_back ({ std::max (a, x.from), std::min (b, x.to), static_cast<double> (note.pitch - s.tune().root()), -1 });
            }
        }
        else
            all.push_back (x);
    for (auto& x : all)
    {
        const bool given = x.top < 0; // (a note of a slide)
        x.top = 0;
        for (int i = x.from; i < x.to; ++i)
            x.top = std::max (x.top, c.v[static_cast<size_t> (i)]);
        if (given)
            continue;
        x.pitch = middleOf ({ c.h.begin() + (x.from + x.to) / 2, c.h.begin() + x.to });
        const auto [lo, hi] = std::minmax_element (c.h.begin() + x.from + (x.length() > 16 ? 8 : 0), c.h.begin() + x.to);
        x.steady = tone && *hi - *lo < .9;
    }
    return all;
}

// attack, decay and sustain that fade like these hits do; how far off they are at most points
struct Fade { double attack = 0, tau = .1, sustain = 1, off = 1; };
Fade fadeOf (const Curve& c, const std::vector<Hit>& hits, double secondsPerCell)
{
    struct Point { double t, v; };
    std::vector<Point> points;
    std::vector<double> rises;
    for (auto& x : hits)
    {
        int at = x.from;
        if (c.v[static_cast<size_t> (x.from)] < .5 * x.top)
            while (at + 1 < x.to && c.v[static_cast<size_t> (at)] < .95 * x.top)
                ++at;
        rises.push_back ((at - x.from) * secondsPerCell);
    }
    Fade best;
    best.attack = middleOf (rises);
    const size_t every = std::max<size_t> (1, hits.size() / 24);
    for (size_t k = 0; k < hits.size(); k += every)
        for (int i = 0; i < 32; ++i)
        {
            const auto& x = hits[k];
            const int cell = x.from + x.length() * i / 32;
            points.push_back ({ (cell - x.from) * secondsPerCell, c.v[static_cast<size_t> (cell)] / x.top });
        }
    for (int a = 0; a <= 28; ++a)
    {
        const double tau = .01 * std::pow (2.0, a / 3.0); // 10 ms to 6 s
        std::vector<double> e;
        for (auto& p : points)
            e.push_back (p.t < best.attack ? -p.t / best.attack : std::exp (-(p.t - best.attack) / tau));
        for (int b = 0; b <= 20; ++b)
        {
            const double sustain = b * .05;
            double sum = 0;
            for (size_t i = 0; i < points.size(); ++i)
            {
                const double y = e[i] < 0 || points[i].t < best.attack ? -e[i] : sustain + (1 - sustain) * e[i];
                sum += (y - points[i].v) * (y - points[i].v);
            }
            if (const double off = std::sqrt (sum / static_cast<double> (points.size())); off < best.off)
                best = { best.attack, tau, sustain, off };
        }
    }
    return best;
}

// the same hit at another pitch or loudness? (all of it, or the same course in less time)
bool alike (const Curve& c, const Hit& a, const Hit& b)
{
    const auto apart = [&] (bool scaled)
    {
        double pitch = 0, loud = 0, weight = 0;
        const int n = std::min (a.length(), b.length());
        for (int i = 0; i < 32; ++i)
        {
            const auto ia = static_cast<size_t> (a.from + (scaled ? a.length() : n) * i / 32), ib = static_cast<size_t> (b.from + (scaled ? b.length() : n) * i / 32);
            const double va = c.v[ia] / a.top, vb = c.v[ib] / b.top, dp = (c.h[ia] - a.pitch) - (c.h[ib] - b.pitch), w = std::min (va, vb);
            pitch += w * dp * dp;
            weight += w;
            loud += (va - vb) * (va - vb) / 32;
        }
        return std::sqrt (pitch / std::max (weight, 1e-6)) > .6 || std::sqrt (loud) > .15;
    };
    return ! apart (false) || ! apart (true);
}

double velocityFor (double part) { return std::clamp ((part - .3) / .7, .02, 1.0); } // (the sampler plays .3 + .7 of it)
double decibels (double x) { return 20 * std::log10 (std::max (x, 1e-3)); }
constexpr double full = .93; // (the sampler's level at full velocity is 1 / .93)
} // namespace

std::vector<Voice> voices (const Score& s, int line, double sr)
{
    const auto& l = s.sheet().lines[static_cast<size_t> (line)];
    const auto n = static_cast<size_t> (s.sheet().beats()) * per;
    Curve c;
    c.h.resize (n);
    c.v.resize (n);
    std::vector<double> x (n);
    for (size_t i = 0; i < n; ++i)
        x[i] = (static_cast<double> (i) + .001) / per;
    s.at (line, x.data(), static_cast<int> (n), c.h.data(), c.v.data());
    for (auto& v : c.v)
        v = heard (v, l.grit);
    const auto hits = hitsOf (s, line, c);
    if (hits.empty())
        return {};
    const double secondsPerBeat = 60 / s.tune().bpm;
    const int key = s.tune().root();
    const auto noteOf = [key] (const Hit& h) { return std::clamp (juce::roundToInt (key + std::clamp (h.pitch, -200.0, 200.0)), 0, 127); };
    const auto noted = [&] (const Hit& h, double top) { return Score::Note { noteOf (h), h.from * 4.0 / per, h.length() * 4.0 / per, velocityFor (h.top / top) }; };
    const auto topOf = [] (const std::vector<Hit>& v) { return std::max_element (v.begin(), v.end(), [] (auto& a, auto& b) { return a.top < b.top; })->top; };

    // the kinds of hits: each would be a sound of its own (the first of each is the one that is heard, the longest)
    std::vector<size_t> order (hits.size());
    std::iota (order.begin(), order.end(), size_t { 0 });
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return hits[a].length() > hits[b].length(); });
    std::vector<std::vector<Hit>> kinds;
    for (const auto i : order)
    {
        const auto& h = hits[i];
        auto it = std::find_if (kinds.begin(), kinds.end(), [&] (auto& k) { return std::abs (k.front().pitch - h.pitch) <= 7 && alike (c, k.front(), h); });
        if (it == kinds.end() && kinds.size() >= 3)
            it = std::min_element (kinds.begin(), kinds.end(), [&] (auto& a, auto& b) { return std::abs (a.front().pitch - h.pitch) < std::abs (b.front().pitch - h.pitch); });
        if (it == kinds.end())
            kinds.push_back ({ h });
        else
            it->push_back (h);
    }

    if (std::all_of (hits.begin(), hits.end(), [] (auto& h) { return h.steady; }))
        if (const auto fade = fadeOf (c, hits, secondsPerBeat / per); fade.off < .16 || kinds.size() > 1)
        {
            // one steady tone, and the piano roll says how long
            Voice v;
            v.sampleRate = sr;
            v.holds = true;
            v.attack = fade.attack;
            v.decay = 3 * fade.tau;
            v.sustain = fade.sustain;
            std::vector<double> pitches, off;
            for (auto& h : hits)
            {
                pitches.push_back (noteOf (h));
                off.push_back (key + h.pitch - noteOf (h));
            }
            v.root = static_cast<int> (std::max (middleOf (pitches), *std::max_element (pitches.begin(), pitches.end()) - 7));
            // two seconds of it go round without a seam: a whole, even number of waves
            const double hz = 440 * std::exp2 ((v.root - 69) / 12.0), waves = std::max (2.0, 2 * std::round (hz));
            const double mean = std::accumulate (off.begin(), off.end(), 0.0) / static_cast<double> (off.size());
            const bool same = std::all_of (off.begin(), off.end(), [mean] (double o) { return std::abs (o - mean) < .1; }); // (all of it between two notes)
            v.fine = 1200 * std::log2 (hz / (waves / 2)) + (same ? 100 * mean : 0);
            const double height = 69 + 12 * std::log2 (waves / 2 / 440) - key;
            v.sound = s.synth (line, static_cast<size_t> (3 * sr), sr, waves, [height] (const double*, int count, double* y, double* loud)
            {
                std::fill (y, y + count, height);
                std::fill (loud, loud + count, 1.0);
            });
            v.loopFrom = .5 / 3;
            v.loopTo = 2.5 / 3;
            const double top = topOf (hits);
            v.gain = decibels (full * top);
            for (auto& h : hits)
                v.notes.push_back (noted (h, top));
            return { v };
        }

    std::vector<Voice> out;
    for (auto& k : kinds)
    {
        const auto model = k.front();
        Voice v;
        v.sampleRate = sr;
        v.root = noteOf (model);
        const double start = (model.from + .001) / per, length = static_cast<double> (model.length()) / per;
        if (length >= 1.5)
            v.beats = length; // (a riser still ends on the beat in another tempo)
        const auto size = static_cast<size_t> (std::llround (length * secondsPerBeat * sr)) + (v.beats > 0 ? 0 : static_cast<size_t> (.007 * sr));
        v.sound = s.synth (line, size, sr, 0, [&] (const double* beat, int count, double* y, double* loud)
        {
            std::vector<double> at (beat, beat + count);
            for (auto& b : at)
                b += start;
            s.at (line, at.data(), count, y, loud);
            for (int i = 0; i < count; ++i)
                if (beat[i] >= length)
                {
                    y[i] = std::numeric_limits<double>::quiet_NaN();
                    loud[i] = 0;
                }
        });
        const double top = topOf (k);
        v.gain = decibels (full * top / model.top);
        std::sort (k.begin(), k.end(), [] (auto& a, auto& b) { return a.from < b.from; });
        for (auto& h : k)
        {
            // (one that fades sooner than the sound does is played softer: as loud altogether)
            double its = 0, heardAs = 0;
            for (int i = 0; i < std::min (h.length(), model.length()); ++i)
            {
                const double x1 = c.v[static_cast<size_t> (h.from + i)] / h.top, x2 = c.v[static_cast<size_t> (model.from + i)] / model.top;
                its += x1 * x1;
                heardAs += x2 * x2;
            }
            auto same = h;
            same.top *= std::min (1.0, std::sqrt (its / std::max (heardAs, 1e-9)));
            v.notes.push_back (noted (same, top));
        }
        out.push_back (std::move (v));
    }
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.notes.front().start < b.notes.front().start; });
    return out;
}

void applyTo (const juce::var& channel, const Voice& v)
{
    const auto m = js::get (channel, "smp");
    js::set (m, "root", static_cast<double> (v.root));
    js::set (m, "fine", v.fine);
    js::set (m, "gain", v.gain);
    const auto env = js::get (m, "env"); // (on, so that a shorter note is a shorter sound)
    js::set (env, "on", true);
    js::set (env, "a", v.attack);
    js::set (env, "d", v.decay);
    js::set (env, "s", v.sustain);
    js::set (env, "r", .012);
    if (v.holds)
    {
        js::set (m, "loop", true);
        js::set (m, "la", v.loopFrom);
        js::set (m, "lb", v.loopTo);
    }
    js::set (js::get (m, "fit"), "beats", v.beats);
}
} // namespace bb::graph
