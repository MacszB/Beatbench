#include "assistant/HelperEdits.h"

#include "model/Lookup.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace bb::assistant
{
using namespace words;

namespace
{
const Cats& melodicCats()
{
    static const Cats c { "Leads", "Plucks", "Keys", "Pads", "Mallets & Bells", "Strings & Brass", "Chords & Stabs", "Bass", "808s", "Vox", "Vocal Chops" };
    return c;
}
bool isDrum (const juce::var& c) { return drumCats().contains (catOf (c)); }
bool isBass (const juce::var& c) { return Cats { "Bass", "808s" }.contains (catOf (c)); }
bool isVocal (const juce::var& c) { return js::get (c, "type").toString() == "vocal"; }

// ---------------------------------------------------------------------------
// what a channel plays in a pattern
struct Note
{
    double p = 60, s = 0, l = 1, v = .8, b = 0;
    double end() const { return s + l; }
};
struct Part
{
    juce::var ch, pat;
    bool roll = false; // notes, not steps
    std::vector<Note> notes;
    std::vector<double> steps;
    int len = 16;
    bool empty() const { return notes.empty() && std::none_of (steps.begin(), steps.end(), [] (double v) { return v > 0; }); }
    String patName() const { return js::get (pat, "name").toString(); }
};
Part partIn (const juce::var& ch, const juce::var& pat)
{
    Part p;
    p.ch = ch;
    p.pat = pat;
    p.len = std::max (16, static_cast<int> (js::toNumber (js::get (pat, "len"))));
    p.steps.assign (static_cast<size_t> (p.len), 0.0);
    const auto cell = js::get (js::get (pat, "data"), idOf (ch));
    if (const auto* ns = js::get (cell, "notes").getArray())
        for (auto& n : *ns)
        {
            const auto num = [&n] (const char* k, double d) { const auto v = js::get (n, k); return js::isNullish (v) ? d : js::toNumber (v); };
            p.notes.push_back ({ num ("p", 60), num ("s", 0), num ("l", 1), num ("v", .8), num ("b", 0) });
        }
    std::sort (p.notes.begin(), p.notes.end(), [] (auto& a, auto& b) { return a.s != b.s ? a.s < b.s : a.p < b.p; });
    if (const auto* st = js::get (cell, "steps").getArray())
        for (int i = 0; i < std::min (p.len, st->size()); ++i)
            p.steps[static_cast<size_t> (i)] = js::toNumber ((*st)[i]);
    p.roll = ! p.notes.empty();
    return p;
}
// in the pattern that is open, else the first one it plays in
Part partOf (const juce::var& ch, const juce::var& S)
{
    auto p = partIn (ch, model::curPat (S));
    if (p.empty())
        if (const auto* pats = js::get (S, "patterns").getArray())
            for (auto& x : *pats)
                if (auto q = partIn (ch, x); ! q.empty())
                    return q;
    return p;
}

void write (const Part& p, Reply& r)
{
    const auto pat = js::get (p.pat, "id");
    if (p.empty())
    {
        r.act ({ { "do", "clear" }, { "channel", idOf (p.ch) }, { "pattern", pat } });
        return;
    }
    if (p.roll)
    {
        juce::Array<juce::var> ns;
        for (auto& n : p.notes)
            ns.add (js::obj ({ { "p", n.p }, { "s", n.s }, { "l", n.l }, { "v", std::round (n.v * 100) / 100 }, { "b", n.b } }));
        r.act ({ { "do", "notes" }, { "channel", idOf (p.ch) }, { "pattern", pat }, { "notes", ns } });
        return;
    }
    String st;
    for (double v : p.steps)
        st << (v <= 0 ? String ("-") : v >= .98 ? String ("x") : String (std::clamp (juce::roundToInt (v * 9), 1, 9)));
    r.act ({ { "do", "steps" }, { "channel", idOf (p.ch) }, { "pattern", pat }, { "steps", st } });
}
void show (const Part& p, Reply& r) { r.act ({ { "do", "open" }, { "window", p.roll ? "roll" : "rack" } }); }

// ---------------------------------------------------------------------------
// notes in the key
struct Scale
{
    int root = 9;
    std::vector<int> steps;
    explicit Scale (const Key& k) : root (k.root)
    {
        const auto* s = model::scaleSteps (k.scale);
        steps = s != nullptr ? *s : *model::scaleSteps ("minor");
    }
    int degree (double pitch) const // the note of the scale at or just under it, counted from C-1's root
    {
        const int p = juce::roundToInt (pitch) - root + 12;
        const int oct = p / 12, in = p % 12;
        int i = 0;
        for (size_t k = 0; k < steps.size(); ++k)
            if (steps[k] <= in)
                i = static_cast<int> (k);
        return oct * static_cast<int> (steps.size()) + i;
    }
    double pitch (int degree) const
    {
        const int n = static_cast<int> (steps.size());
        return root - 12 + 12 * (degree / n) + steps[static_cast<size_t> (degree % n)];
    }
    bool has (double p) const { return std::find (steps.begin(), steps.end(), ((juce::roundToInt (p) - root) % 12 + 12) % 12) != steps.end(); }
    double moved (double p, int by) const { return pitch (std::max (0, degree (p) + by)); }
};

template <typename T>
const T& oneOf (const std::vector<T>& a, juce::Random& r) { return a[static_cast<size_t> (r.nextInt (static_cast<int> (a.size())))]; }

double range (double p) { while (p < 24) p += 12; while (p > 96) p -= 12; return p; }
bool samePart (const Part& a, const Part& b)
{
    if (a.notes.size() != b.notes.size() || a.steps != b.steps)
        return false;
    for (size_t i = 0; i < a.notes.size(); ++i)
        if (a.notes[i].p != b.notes[i].p || a.notes[i].s != b.notes[i].s || a.notes[i].l != b.notes[i].l)
            return false;
    return true;
}
bool isChordal (const Part& p) // three notes at once somewhere
{
    std::map<double, int> at;
    for (auto& n : p.notes)
        if (++at[n.s] >= 3)
            return true;
    return false;
}

// the chords of a pattern: where each starts and its lowest note
struct Hold { double s, l; int root; };
std::vector<Hold> chordsOf (const juce::var& S, const juce::var& pat)
{
    std::vector<Hold> out;
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
        {
            if (isDrum (c) || isBass (c))
                continue;
            const auto p = partIn (c, pat);
            if (! isChordal (p))
                continue;
            for (size_t i = 0; i < p.notes.size();)
            {
                size_t k = i;
                std::set<int> pcs;
                for (; k < p.notes.size() && p.notes[k].s == p.notes[i].s; ++k)
                    pcs.insert (juce::roundToInt (p.notes[k].p) % 12);
                if (pcs.size() >= 3)
                {
                    // the root: the note with a third and a fifth above it, else the lowest
                    int root = juce::roundToInt (p.notes[i].p) % 12;
                    for (int x : pcs)
                        if ((pcs.count ((x + 3) % 12) != 0 || pcs.count ((x + 4) % 12) != 0) && pcs.count ((x + 7) % 12) != 0)
                            root = x;
                    out.push_back ({ p.notes[i].s, 0, root });
                }
                i = k;
            }
            break;
        }
    for (size_t i = 0; i < out.size(); ++i)
        out[i].l = (i + 1 < out.size() ? out[i + 1].s : std::max (16.0, js::toNumber (js::get (pat, "len")))) - out[i].s;
    return out;
}

// ---------------------------------------------------------------------------
// which bit of the part: "the ending", "the last two notes", "bar 2"
struct Region
{
    double from = 0, to = 0;
    int lastNotes = 0, firstNotes = 0;
    String say;
    int way = 0;       // up or down
    bool home = false; // it ends on the root
};
std::optional<Region> regionIn (const String& t, int len)
{
    const auto cut = replaced (t, L"\\b(low|top|high|bottom) ?end\\b|\\bend of (the |this |my )?(song|track|playlist|arrangement)\\b|\\bstart(ed)? (it |the \\w+ |that )?(over|again|fresh|from scratch)\\b|^start\\b|\\bto start with\\b", L" ");
    const double tail = std::clamp (len / 4, 4, 16);
    const auto count = [] (const String& s) { return s.trim().isEmpty() ? 1 : has (s, L"few") ? 3 : has (s, L"couple") ? 2 : std::max (1, s.getIntValue()); };
    if (const auto m = match (cut, L"\\b(last|final|first|opening) ((?:\\d+|few|couple(?: of)?) )?(?:notes?|chords?|hits?|kicks?|snares?|claps?|(?:hi.?)?hats?)\\b"); ! m.isEmpty())
    {
        Region g { 0, static_cast<double> (len), 0, 0, "the " + m[1] + " " + m[2] + (m[0].contains ("chord") ? "chord" : "note") + (count (m[2]) > 1 ? "s" : "") };
        (m[1].startsWith ("f") && m[1] != "final" ? g.firstNotes : m[1] == "opening" ? g.firstNotes : g.lastNotes) = count (m[2]);
        return g;
    }
    if (const auto m = match (cut, L"\\b(last|final|first) ((?:\\d+|few|couple(?: of)?) )?(bars?|measures?|beats?|steps?|hits?)\\b"); ! m.isEmpty())
    {
        const double n = std::min<double> (len, count (m[2]) * (m[3].startsWith ("b") && ! m[3].startsWith ("beat") ? 16 : m[3].startsWith ("m") ? 16 : m[3].startsWith ("beat") ? 4 : 1));
        const bool first = m[1] == "first";
        return Region { first ? 0 : len - n, first ? n : static_cast<double> (len), 0, 0, "the " + m[1] + " " + m[2] + m[3] };
    }
    if (has (cut, L"\\b(second|last|other|2nd) half\\b"))
        return Region { len / 2.0, static_cast<double> (len), 0, 0, "the second half" };
    if (has (cut, L"\\bfirst half\\b"))
        return Region { 0, len / 2.0, 0, 0, "the first half" };
    if (const auto m = match (cut, L"\\b(?:bar|measure) (\\d+)\\b|\\b(second|2nd|third|3rd|fourth|4th) (?:bar|measure)\\b"); ! m.isEmpty())
    {
        const int n = m[1].isNotEmpty() ? m[1].getIntValue() : m[2].startsWith ("s") || m[2].startsWith ("2") ? 2 : m[2].startsWith ("t") || m[2].startsWith ("3") ? 3 : 4;
        if (n >= 1 && (n - 1) * 16 < len)
            return Region { (n - 1) * 16.0, std::min<double> (len, n * 16), 0, 0, "bar " + String (n) };
        return Region { 0, 0, 0, 0, "bar " + String (n) }; // it has none
    }
    if (has (cut, L"\\bmiddle\\b") && ! has (cut, L"\\b(in|to|at) the middle\\b"))
        return Region { len / 4.0, len * .75, 0, 0, "the middle" };
    if (has (cut, L"\\b(end|ends|ending|endings|tail end|outro|resolution|resolves?|(last|final) (bit|part|section))\\b"))
        return Region { len - tail, static_cast<double> (len), 0, 0, "the ending" };
    if (has (cut, L"\\b(start|starts|beginning|opening|intro|first (bit|part|section))\\b"))
        return Region { 0, tail, 0, 0, "the beginning" };
    return std::nullopt;
}
void fixed (Region& g, const Part& p) // the last notes as a stretch of the pattern
{
    std::vector<double> at;
    if (p.roll)
        for (auto& n : p.notes)
            at.push_back (n.s);
    else
        for (size_t i = 0; i < p.steps.size(); ++i)
            if (p.steps[i] > 0)
                at.push_back (static_cast<double> (i));
    at.erase (std::unique (at.begin(), at.end()), at.end());
    if (at.empty())
        return;
    if (g.lastNotes > 0)
        g.from = at[at.size() - std::min (at.size(), static_cast<size_t> (g.lastNotes))];
    if (g.firstNotes > 0)
        g.to = static_cast<size_t> (g.firstNotes) < at.size() ? at[static_cast<size_t> (g.firstNotes)] : p.len;
}

// ---------------------------------------------------------------------------
// the edits
void cutOut (Part& p, double from, double to)
{
    std::erase_if (p.notes, [=] (auto& n) { return n.s >= from && n.s < to; });
    for (auto& n : p.notes)
        if (n.s < from && n.end() > from && to >= p.len)
            n.l = from - n.s;
    for (int i = static_cast<int> (std::ceil (from)); i < std::min<int> (p.len, static_cast<int> (std::ceil (to))); ++i)
        p.steps[static_cast<size_t> (i)] = 0;
}

void newStretch (Part& p, const Region& g, const Scale& sc, juce::Random& rnd)
{
    const double size = g.to - g.from;
    if (! p.roll)
    {
        // other hits there, about as many
        const bool had = std::any_of (p.steps.begin() + static_cast<int> (g.from), p.steps.begin() + static_cast<int> (g.to), [] (double v) { return v > 0; });
        static const std::vector<std::vector<int>> some { { 0, 3 }, { 0, 2, 3 }, { 1, 3 }, { 2, 3 }, { 0, 1, 2, 3 }, { 2 } };
        for (int i = static_cast<int> (g.from); i < g.to; i += 4)
        {
            const auto& f = oneOf (some, rnd);
            for (int k = 0; k < 4 && i + k < g.to; ++k)
                p.steps[static_cast<size_t> (i + k)] = std::find (f.begin(), f.end(), k) != f.end() && (had || i + 4 >= g.to) ? (k == 0 ? 1.0 : .8) : 0;
        }
        return;
    }
    if (isChordal (p))
    {
        // the chords there move to other steps of the scale, together
        static const std::vector<int> by { -3, -2, 1, 2, 3, -1 };
        std::map<double, int> move;
        for (auto& n : p.notes)
            if (n.s >= g.from && n.s < g.to)
            {
                if (move.count (n.s) == 0)
                    move[n.s] = oneOf (by, rnd);
                n.p = range (sc.moved (n.p, move[n.s]));
            }
        return;
    }
    double before = p.notes.empty() ? 60 : p.notes.front().p, old = p.notes.empty() ? 60 : p.notes.back().p, vol = .8;
    for (auto& n : p.notes)
        if (n.s < g.from)
        {
            before = n.p;
            vol = n.v;
        }
    cutOut (p, g.from, g.to);
    static const std::vector<std::vector<double>> figures { { 0, .5 }, { 0, .25, .5 }, { 0, .375, .75 }, { 0, .25, .5, .75 }, { 0, .75 }, { 0, .125, .25, .5 }, { .25, .5, .75 } };
    const double unit = std::min (size, 16.0);
    const bool closing = g.to >= p.len;
    int deg = sc.degree (before);
    for (double at = g.from; at < g.to; at += unit)
    {
        std::vector<double> f;
        for (double x : oneOf (figures, rnd))
            if (const double s = std::round (x * unit); f.empty() || s > f.back())
                f.push_back (s);
        const int dir = g.way != 0 ? g.way : rnd.nextBool() ? 1 : -1;
        for (size_t i = 0; i < f.size(); ++i)
        {
            deg += dir * oneOf (g.way != 0 ? std::vector<int> { 1, 1, 2 } : std::vector<int> { 1, 1, 2, -1 }, rnd);
            while (sc.pitch (std::max (0, deg)) > before + 9)
                deg -= 2;
            while (sc.pitch (std::max (0, deg)) < before - 9)
                deg += 2;
            double pitch = sc.pitch (std::max (0, deg));
            if (closing && at + unit >= g.to && i + 1 == f.size())
            {
                // it lands on the root, third or fifth nearest, but not where it landed before
                double best = pitch, d = 99;
                for (int k = -8; k <= 8; ++k)
                    if (const int dg = sc.degree (before) + k; dg >= 0)
                        if (const int in = dg % static_cast<int> (sc.steps.size()); in == 0 || (! g.home && (in == 2 || in == 4)))
                            if (const double x = sc.pitch (dg); (g.home || x != old) && std::abs (x - pitch) < d)
                            {
                                d = std::abs (x - pitch);
                                best = x;
                            }
                pitch = best;
            }
            const double s = at + f[i], next = i + 1 < f.size() ? at + f[i + 1] : std::min (g.to, at + unit);
            if (s < g.to)
                p.notes.push_back ({ range (pitch), s, std::max (.5, next - s), vol });
        }
    }
    std::sort (p.notes.begin(), p.notes.end(), [] (auto& a, auto& b) { return a.s < b.s; });
}

int weightOf (int step) { const int i = step % 16; return i == 0 ? 5 : i % 8 == 0 ? 4 : i % 4 == 0 ? 3 : i % 2 == 0 ? 2 : 1; } // how strong a beat it is

void sparser (Part& p, double amt)
{
    std::vector<size_t> on;
    if (p.roll)
    {
        // whole chords go, not notes of them
        std::vector<double> at;
        for (auto& n : p.notes)
            if (at.empty() || at.back() != n.s)
                at.push_back (n.s);
        const size_t keep = std::max<size_t> (1, static_cast<size_t> (std::ceil (static_cast<double> (at.size()) * (amt < 1 ? .8 : amt > 1 ? .4 : .6))));
        auto order = at;
        std::stable_sort (order.begin(), order.end(), [] (double a, double b) { return weightOf (juce::roundToInt (a)) > weightOf (juce::roundToInt (b)); });
        order.resize (std::min (order.size(), keep == at.size() && at.size() > 1 ? keep - 1 : keep));
        const std::set<double> stay (order.begin(), order.end());
        std::erase_if (p.notes, [&] (auto& n) { return stay.count (n.s) == 0; });
        for (auto& n : p.notes) // and what is left rings into the gaps
        {
            const auto next = stay.upper_bound (n.s);
            n.l = std::min ((next == stay.end() ? p.len : *next) - n.s, std::max (n.l, 4.0));
        }
        return;
    }
    for (size_t i = 0; i < p.steps.size(); ++i)
        if (p.steps[i] > 0)
            on.push_back (i);
    std::stable_sort (on.begin(), on.end(), [] (size_t a, size_t b) { return weightOf (static_cast<int> (a)) > weightOf (static_cast<int> (b)); });
    size_t keep = std::max<size_t> (1, static_cast<size_t> (std::ceil (static_cast<double> (on.size()) * (amt < 1 ? .75 : amt > 1 ? .35 : .5))));
    if (keep == on.size() && on.size() > 1)
        --keep;
    for (size_t k = keep; k < on.size(); ++k)
        p.steps[on[k]] = 0;
}

void busier (Part& p, const Scale& sc, double amt, juce::Random& rnd)
{
    if (p.roll)
    {
        std::vector<Note> more;
        const bool chords = isChordal (p);
        for (auto& n : p.notes)
        {
            if (n.l < 2 || (! chords && amt < 1 && rnd.nextBool()))
                continue;
            const double half = std::max (1.0, std::floor (n.l / 2));
            auto x = n;
            x.s = n.s + half;
            x.l = n.l - half;
            x.v = n.v * .85;
            if (! chords)
                x.p = range (sc.moved (n.p, oneOf (std::vector<int> { 1, -1, 2, -2 }, rnd)));
            n.l = half;
            more.push_back (x);
        }
        if (more.empty() && ! p.notes.empty()) // all short: fill the gaps
            for (size_t i = 0; i < p.notes.size(); ++i)
            {
                const double next = i + 1 < p.notes.size() ? p.notes[i + 1].s : p.len;
                if (next - p.notes[i].end() >= 1)
                    more.push_back ({ range (sc.moved (p.notes[i].p, rnd.nextBool() ? 1 : -1)), p.notes[i].end(), 1, p.notes[i].v * .8 });
            }
        p.notes.insert (p.notes.end(), more.begin(), more.end());
        std::sort (p.notes.begin(), p.notes.end(), [] (auto& a, auto& b) { return a.s < b.s; });
        return;
    }
    const auto cat = catOf (p.ch);
    const auto off = [&] (int i, double v) { auto& x = p.steps[static_cast<size_t> (i)]; if (x <= 0) { x = v; return true; } return false; };
    if (cat == "Hats" || cat == "Percussion")
    {
        bool any = false;
        for (int i = 0; i < p.len; i += 2)
            any = off (i, .8) || any;
        if (! any || amt > 1)
            for (int i = 1; i < p.len; i += 2)
                off (i, .5);
        return;
    }
    static const std::map<String, std::vector<int>> spots { { "Kicks", { 10, 7, 3, 14, 6, 11 } }, { "Snares", { 15, 7, 10, 9 } }, { "Claps", { 15, 11, 7 } }, { "Open Hats", { 6, 14, 10, 2 } } };
    static const std::vector<int> usual { 3, 11, 6, 14, 10, 7 };
    const auto it = spots.find (cat);
    for (int bar = 0; bar < p.len; bar += 16)
    {
        int left = amt < 1 ? 1 : amt > 1 ? 4 : 2;
        for (int i : it != spots.end() ? it->second : usual)
            if (left > 0 && bar + i < p.len && off (bar + i, cat == "Snares" || cat == "Claps" ? .45 : .8))
                --left;
    }
}

void vary (Part& p, const Scale& sc, double amt, juce::Random& rnd)
{
    if (! p.roll)
    {
        // one or two hits a bar move, mostly late in it; the main beats stay
        for (int bar = 0; bar < p.len; bar += 16)
            for (int n = amt > 1 ? 3 : 2; --n >= 0;)
            {
                const int i = bar + oneOf (std::vector<int> { 3, 6, 7, 9, 10, 11, 13, 14, 15 }, rnd);
                if (i < p.len)
                    p.steps[static_cast<size_t> (i)] = p.steps[static_cast<size_t> (i)] > 0 ? 0 : .75;
            }
        return;
    }
    if (isChordal (p))
    {
        // a chord or two turned over: the lowest note goes up an octave; the last one changes
        std::vector<double> at;
        for (auto& n : p.notes)
            if (at.empty() || at.back() != n.s)
                at.push_back (n.s);
        for (size_t i = 1; i < at.size(); i += 2)
            for (auto& n : p.notes)
                if (n.s == at[i])
                {
                    n.p = range (n.p + 12); // (sorted: the lowest of the chord comes first)
                    break;
                }
        Region g { at.back(), static_cast<double> (p.len) };
        newStretch (p, g, sc, rnd);
        return;
    }
    // the first beat of every bar stays, so it is still the same tune
    size_t moved = 0;
    for (size_t i = 1; i < p.notes.size(); ++i)
        if (auto& n = p.notes[i]; std::fmod (n.s, 16.0) != 0 && rnd.nextDouble() < std::min (.8, .4 * amt + .1))
        {
            n.p = range (sc.moved (n.p, oneOf (std::vector<int> { 1, -1, 2, -2, 3 }, rnd)));
            ++moved;
        }
    if (moved == 0 && ! p.notes.empty())
        p.notes.back().p = range (sc.moved (p.notes.back().p, rnd.nextBool() ? 2 : -2));
    for (size_t i = 0; i < p.notes.size(); ++i)
        if (p.notes[i].l >= 3)
        {
            // one long note gets a step on the way
            auto x = p.notes[i];
            x.s += x.l - 1;
            x.l = 1;
            x.p = range (sc.moved (x.p, 1));
            x.v *= .85;
            p.notes[i].l -= 1;
            p.notes.insert (p.notes.begin() + static_cast<long long> (i) + 1, x);
            break;
        }
}

void speed (Part& p, bool faster)
{
    if (faster)
    {
        std::vector<Note> ns;
        for (int k = 0; k < 2; ++k)
            for (auto n : p.notes)
            {
                n.s = n.s / 2 + k * p.len / 2.0;
                n.l = std::max (.25, n.l / 2);
                ns.push_back (n);
            }
        p.notes = ns;
        std::vector<double> st (p.steps.size(), 0.0);
        for (size_t i = 0; i < p.steps.size(); ++i)
            if (p.steps[i] > 0)
            {
                st[i / 2] = std::max (st[i / 2], p.steps[i]);
                st[i / 2 + st.size() / 2] = std::max (st[i / 2 + st.size() / 2], p.steps[i]);
            }
        p.steps = st;
        return;
    }
    std::erase_if (p.notes, [&] (auto& n) { return n.s * 2 >= p.len; });
    for (auto& n : p.notes)
    {
        n.s *= 2;
        n.l = std::min (n.l * 2, p.len - n.s);
    }
    std::vector<double> st (p.steps.size(), 0.0);
    for (size_t i = 0; i * 2 < p.steps.size(); ++i)
        st[i * 2] = p.steps[i];
    p.steps = st;
}

void roll (Part& p, double from, double to)
{
    const int a = std::max (0, static_cast<int> (from)), b = std::min (p.len, static_cast<int> (to));
    if (p.roll)
    {
        const double pitch = p.notes.front().p;
        cutOut (p, a, b);
        for (int i = a * 2; i < b * 2; ++i)
            p.notes.push_back ({ pitch, i / 2.0, .5, .45 + .5 * (i - a * 2) / std::max (1, b * 2 - a * 2) });
        return;
    }
    for (int i = a; i < b; ++i)
        p.steps[static_cast<size_t> (i)] = std::clamp (.45 + .55 * (i - a + 1) / std::max (1, b - a), 0.0, 1.0);
}

std::vector<double> maskOf (const String& steps)
{
    std::vector<double> m;
    for (int i = 0; i < steps.length(); ++i)
        m.push_back (steps[i] == '-' ? 0 : 1);
    return m;
}

// ---------------------------------------------------------------------------
// another sound of the same kind: "a softer pad", "a better kick"
String otherSound (const juce::var& ch, const String& t, juce::Random& rnd, std::vector<String>& tried)
{
    static const std::vector<std::pair<const wchar_t*, std::vector<const char*>>> like {
        { L"\\bsoft(er)?|gentl(e|er)|smooth(er)?|calm(er)?|mellow(er)?|less harsh\\b", { "soft", "mellow", "warm", "smooth", "felt", "gentle", "sine" } },
        { L"\\bhard(er)?|heav(y|ier)|punch(y|ier)|aggressive|stronger|bigger|fat(ter)?|harder.?hitting\\b", { "hard", "punch", "heavy", "fat", "big", "boom", "stomp", "dist" } },
        { L"\\bwarm(er)?|analog(ue)?|vintage|old(er)?.?school|retro\\b", { "warm", "analog", "vintage", "tape", "lofi", "lo-fi", "soft" } },
        { L"\\bbright(er)?|crisp(er|ier|y)?|clean(er)?|sharp(er)?|shin(y|ier)\\b", { "bright", "crisp", "clean", "glass", "sharp", "air" } },
        { L"\\bdark(er)?|scar(y|ier)|creep(y|ier)|evil|horror\\b", { "dark", "deep", "ghost", "low", "haunt", "drone" } },
        { L"\\bdeep(er)?|low(er)?|sub(by)?\\b", { "deep", "sub", "low", "boom", "long" } },
        { L"\\bshort(er)?|tight(er)?|snapp(y|ier)|dry(er)?\\b", { "tight", "short", "snap", "dry", "click" } },
        { L"\\blong(er)?\\b", { "long", "boom", "sustain" } },
        { L"\\bgritt(y|ier)|dirt(y|ier)|distorted|crunch(y|ier)|nast(y|ier)\\b", { "dist", "grit", "dirty", "crunch", "scream", "hard" } },
        { L"\\blo.?fi|dust(y|ier)\\b", { "lofi", "lo-fi", "dust", "vinyl", "tape" } },
        { L"\\bdream(y|ier)|ethereal|airy|spac(ey|ier)\\b", { "dream", "air", "ether", "space", "glass", "shimmer" } },
    };
    const auto& cat = model::SoundCatalog::builtIn();
    const auto now = js::get (ch, "type").toString();
    const bool real = has (t, L"\\b(real|live|acoustic|organic|natural|recorded|human)\\b"), synth = has (t, L"\\b(synthetic|electronic|digital|synthy)\\b");
    const auto all = cat.inCategory (catOf (ch), real ? model::SoundNature::organic : synth ? model::SoundNature::synthetic : model::SoundNature::all);
    std::vector<String> fit, rest;
    tried.push_back (now);
    if (std::all_of (all.begin(), all.end(), [&tried] (auto* s) { return std::find (tried.begin(), tried.end(), s->id) != tried.end(); }))
        tried = { now };
    for (auto* s : all)
    {
        if (std::find (tried.begin(), tried.end(), s->id) != tried.end())
            continue;
        rest.push_back (s->id);
        const auto name = s->name.toLowerCase();
        for (auto& [re, words] : like)
            if (has (t, re) && std::any_of (words.begin(), words.end(), [&name] (auto* w) { return name.contains (w); }))
            {
                fit.push_back (s->id);
                break;
            }
    }
    return ! fit.empty() ? oneOf (fit, rnd) : ! rest.empty() ? oneOf (rest, rnd) : String();
}

constexpr auto hateRe = L"\\b(trash|garbage|ass|sucks?|bad|awful|terrible|horrible|ugly|wack|mid|lame|cringe|cheesy|don'?t like|do not like|dislike|hate|not feeling|not a fan|not vibing|tired of|sick of|over it|(sounds?|is|are|feels?) (so |a bit |kinda |really |pretty )?(weird|off|wrong|bad|awful|terrible|random|messy))\\b";
constexpr auto otherRe = L"\\b(different|another|new|fresh|other|random|better|cooler|nicer|alternative|crazier|sicker|harder.?hitting)\\b";
constexpr auto changeRe = L"^(change|switch|alter|modify|edit|tweak|redo|re.?do|rewrite|re.?write|remake|re.?make|regenerate|re.?generate|re.?roll|randomi[sz]e|rework|revise|redesign|reimagine|re.?imagine|refresh|replace|remix|swap|improve|fix|start (over|again) (on|with)|start (the|my) .*(over|again|from scratch|fresh)|do (the|my) .*(over|again|differently))\\b";
constexpr auto varyRe = L"\\b(vary|varied|variations?|variety|interesting|less (boring|repetitive|predictable|plain|basic|generic)|(slightly|a (little )?(bit|little|tad|touch)) different|catch(y|ier)|funk(y|ier)|groov(e|y|ier)( more)?|more (melodic|movement|motion|fun|exciting|unique|creative|expressive|soul|character)|evolve|develop|(is|are|sounds?|feels?|gets?|getting|kinda|too|so) (too |so |a bit |a little |kinda |kind of |pretty |really |very )*(boring|repetitive|plain|basic|predictable|bland|stale|generic|the same|dull|flat))\\b|(it|this|that|\\w)'s (so |too |a bit |kinda |really |pretty )*(boring|repetitive|plain|basic|predictable|bland|stale|generic|the same|dull|flat)\\b|^(change|switch|mix|spice|shake|freshen|flip|jazz|liven|dress)\\b.*\\bup\\b|\\b(spice|spicier|freshen|shake)\\b";
} // namespace

// ---------------------------------------------------------------------------
Key songKey (const juce::var& S)
{
    Key k;
    const auto set = js::get (S, "scale").toString();
    if (set != "off" && model::scaleSteps (set) != nullptr)
        return { static_cast<int> (js::toNumber (js::get (S, "key"))) % 12, set, true };
    // the key most of the notes fit, with weight on how long they are and on the bass
    std::array<double, 12> w {};
    int n = 0;
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (! isDrum (c) && ! isVocal (c))
                if (const auto* pats = js::get (S, "patterns").getArray())
                    for (auto& p : *pats)
                        for (auto& x : partIn (c, p).notes)
                        {
                            w[static_cast<size_t> (juce::roundToInt (x.p) % 12)] += std::min (8.0, x.l) * (isBass (c) ? 2 : 1);
                            ++n;
                        }
    if (n < 6)
        return k;
    double best = -1e9;
    for (int root = 0; root < 12; ++root)
        for (auto* scale : { "minor", "major" })
        {
            const auto& st = *model::scaleSteps (scale);
            double v = 0;
            for (int i = 0; i < 12; ++i)
                v += w[static_cast<size_t> ((root + i) % 12)] * (std::find (st.begin(), st.end(), i) != st.end() ? 1 : -2);
            v += w[static_cast<size_t> (root)] * .6 + w[static_cast<size_t> ((root + 7) % 12)] * .2;
            if (v > best)
            {
                best = v;
                k = { root, scale, true };
            }
        }
    return k;
}

voice::Feel songFeel (const juce::var& S)
{
    voice::Feel f;
    const double bpm = std::max (40.0, js::toNumber (js::get (S, "bpm")));
    f.swing = std::clamp (js::toNumber (js::get (S, "swing")), 0.0, 1.0);
    double onThree = 0, onTwoAndFour = 0, kicks = 0, onEveryBeat = 0, hits = 0, bars = 0, ringing = 0, played = 0;
    bool eights = false;
    const auto* chans = js::get (S, "channels").getArray();
    const auto* pats = js::get (S, "patterns").getArray();
    if (chans == nullptr || pats == nullptr)
        return f;
    for (auto& pat : *pats)
    {
        double here = 0;
        for (auto& c : *chans)
        {
            if (isVocal (c))
                continue;
            const auto part = partIn (c, pat);
            if (part.empty())
                continue;
            if (isDrum (c))
            {
                const auto cat = catOf (c);
                std::vector<int> at;
                for (int i = 0; i < part.len; ++i)
                    if (part.steps[static_cast<size_t> (i)] > 0)
                        at.push_back (i);
                for (auto& n : part.notes)
                    at.push_back (juce::roundToInt (n.s));
                for (const int i : at)
                {
                    const int s = i % 16;
                    if (cat == "Snares" || cat == "Claps")
                        (s == 8 ? onThree : s == 4 || s == 12 ? onTwoAndFour : hits) += 1;
                    if (cat == "Kicks")
                    {
                        ++kicks;
                        onEveryBeat += s % 4 == 0 ? 1 : 0;
                    }
                }
                here += static_cast<double> (at.size());
                bars = std::max (bars, part.len / 16.0);
                hits += static_cast<double> (at.size()) / (part.len / 16.0);
            }
            else
            {
                eights = eights || catOf (c) == "808s";
                for (auto& n : part.notes)
                {
                    f.notes[static_cast<size_t> ((juce::roundToInt (n.p) % 12 + 12) % 12)] += std::min (8.0, n.l);
                    if (! isBass (c))
                    {
                        ringing += n.l;
                        ++played;
                    }
                }
            }
        }
        f.heard = f.heard || here > 0;
    }
    f.heard = f.heard || played > 0;
    const bool drums = kicks + onThree + onTwoAndFour + hits > 0;
    f.halfTime = bpm >= 110 && onThree > onTwoAndFour;
    const bool four = kicks >= 4 && onEveryBeat / kicks > .85 && ! f.halfTime;
    const double pace = f.halfTime ? bpm / 2 : bpm;
    f.energy = ! drums ? .25 : std::clamp (.25 + hits / 40 + (pace - 80) / 200 + (f.halfTime && eights ? .15 : 0), .1, 1.0);
    // sung over house, slow chords and few drums; rapped over busy half-time ones
    f.melodic = std::clamp (.45 + (four ? .25 : 0) + (played > 0 ? std::clamp ((ringing / played - 2) * .06, -.1, .25) : -.1) + (drums ? 0 : .2) - (f.halfTime ? .2 : 0) - (eights ? .1 : 0) - (! four && pace < 100 && drums ? .1 : 0), .1, .95);
    const auto k = songKey (S);
    f.about << juce::String (bpm, bpm == std::floor (bpm) ? 0 : 1) << " BPM";
    if (k.known)
        f.about << ", " << model::noteNames()[static_cast<size_t> (k.root)] << " " << k.scale.replaceCharacter ('-', ' ');
    if (f.halfTime)
        f.about << ", half-time drums";
    else if (four)
        f.about << ", a kick on every beat";
    if (f.swing >= .05)
        f.about << ", swing";
    return f;
}

// ---------------------------------------------------------------------------
bool editCommand (const String& t, const String& raw, Context& cx, Reply& r, const Writer& w)
{
    const auto& S = cx.S;
    // a new one, beside what is there, is for the makers; names and windows are for the others
    if (has (t, L"^(make|write|create|compose|generate|cook|build|produce|start|do|play)\\b( me| us)? (an?|some|new|another|\\d+)\\b") || has (t, L"^(rename|name|call|open|show|go to|play(?!.*\\b(twice|half|fast(er)?|slow(er)?|higher|lower|backwards|longer|shorter)\\b)|stop|loop|mute|unmute|solo|unsolo|undo)\\b") || has (t, L"\\b(tempo|bpm|key of|piano roll|playlist|sampler|side.?chain|mixer|recording|vocals?)\\b"))
        return false;
    if (has (t, L"^(change|put|bring|switch|turn|move|take|get) (it|that|them|this) back\\b")) // (undo's)
        return false;
    const Scale sc (songKey (S));
    const auto amt = amountOf (t);
    const auto percentish = percentIn (t).has_value() && ! has (t, L"\\bhalf (of )?(the|my) \\w+s\\b|\\b(first|second|last|other) half\\b|\\bhalf.?time\\b");

    // --- "copy the lead to the pad", "make the bass follow the chords"
    const auto between = [&] (const wchar_t* re) -> std::optional<std::pair<Targets, Targets>>
    {
        const auto m = match (t, re);
        if (m.isEmpty())
            return std::nullopt;
        auto a = targetsIn (m[1], S), b = targetsIn (m[2], S);
        if (a.list.empty() && has (m[1], itRe))
            a = cx.resolve (m[1], true);
        return a.list.empty() || b.list.empty() || a.all || b.all ? std::nullopt : std::optional (std::pair { a, b });
    };
    if (const auto two = between (L"^(?:copy|duplicate|clone|paste|give)\\b(.*?)\\b(?:to|onto|on|into|over to)\\b(.*)$"); two && ! has (t, L"^give\\b"))
    {
        const auto from = partOf (two->first.list.front(), S);
        if (from.empty())
        {
            r.say.add ("The " + nameOf (from.ch) + " has nothing to copy yet. Say \"write a melody on the " + nameOf (from.ch).toLowerCase() + "\" first.");
            return true;
        }
        for (auto& c : two->second.list)
            if (idOf (c) != idOf (from.ch) && ! isVocal (c))
            {
                auto p = from;
                p.ch = c;
                write (p, r);
            }
        r.act ({ { "do", "open" }, { "window", from.roll ? "roll" : "rack" } });
        cx.about (two->second);
        r.say.add (two->second.names().substring (0, 1).toUpperCase() + two->second.names().substring (1) + (two->second.list.size() > 1 ? " play" : " plays") + " the same as the " + nameOf (from.ch) + " now, in " + from.patName() + ".");
        return true;
    }
    if (const auto m = match (t, L"^(?:make|get|have|turn|bring|i want) (.*?)(?: (?:a bit|a little|slightly|much|a lot))? (louder|quieter|softer|higher in the mix|lower in the mix) than (.*)$"); ! m.isEmpty())
        if (const auto a = targetsIn (m[1], S), b = targetsIn (m[3], S); ! a.list.empty() && ! b.list.empty())
        {
            const bool up = m[2] == "louder" || m[2].startsWith ("higher");
            double at = up ? 0 : 1;
            for (auto& c : b.list)
                at = up ? std::max (at, cx.value (c, "vol", .8)) : std::min (at, cx.value (c, "vol", .8));
            const double v = std::clamp (at + (up ? .1 : -.12), .02, 1.0);
            if (up && at > .9) // no room above: the others make it
                for (auto& c : b.list)
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "vol", std::clamp (cx.value (c, "vol", .8) - .15, 0.0, 1.0) } });
            for (auto& c : a.list)
                r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "vol", v } });
            cx.about (a);
            r.say.add ("Set " + a.names() + " to " + String (juce::roundToInt (v * 100)) + "%, " + (up ? "above " : "below ") + b.names() + ".");
            return true;
        }
    if (const auto two = has (t, L"\\b(doesn'?t|don'?t|not|isn'?t|aren'?t)\\b") ? std::nullopt : between (L"^(?:make|let|have|get|lock)?\\s*(.*?)\\b(?:follows?|match(?:es)?|lock(?:ed|s)?(?: in)? (?:to|with)|(?:hits?|plays?) (?:with|when|together with|at the same time as|along with)|in (?:sync|time) with|go(?:es)? with|fits?|plays? the same (?:notes |rhythm |thing )?as|copy|to|plays?)\\b(.*)$");
        two && has (t, L"\\b(follows?|match(es)?|lock|locked|(hits?|plays?) (with|when|together with|at the same time as|along with)|in (sync|time) with|goes? with|fits?|plays? the same|copy|plays? the)\\b") && idOf (two->first.list.front()) != idOf (two->second.list.front()))
    {
        auto p = partOf (two->first.list.front(), S);
        const auto lead = partOf (two->second.list.front(), S);
        if (lead.empty() || isVocal (p.ch))
            return false;
        if (p.empty() || lead.len > p.len)
        {
            p.pat = lead.pat;
            p = partIn (p.ch, p.pat);
        }
        const auto chords = chordsOf (S, isDrum (lead.ch) ? p.pat : lead.pat);
        const auto rootAt = [&] (double s)
        {
            int root = sc.root;
            for (auto& c : chords)
                if (c.s <= s)
                    root = c.root;
            return 24 + (root + 3) % 12 + 9.0;
        };
        String how;
        if (isDrum (lead.ch) && ! isDrum (p.ch))
        {
            // the rhythm of the drum, with the notes it had there
            std::vector<double> at;
            for (int i = 0; i < p.len; ++i)
                if (lead.steps[static_cast<size_t> (i % lead.len)] > 0)
                    at.push_back (i);
            if (at.empty())
                return false;
            std::vector<Note> ns;
            for (size_t i = 0; i < at.size(); ++i)
            {
                double pitch = rootAt (at[i]);
                for (auto& n : p.notes)
                    if (n.s <= at[i])
                        pitch = n.p;
                ns.push_back ({ pitch, at[i], std::clamp ((i + 1 < at.size() ? at[i + 1] : p.len) - at[i], .5, 4.0), .85 });
            }
            p.notes = ns;
            how = "hits when the " + nameOf (lead.ch) + " does";
        }
        else if (isBass (p.ch) && ! chords.empty())
        {
            std::vector<Note> ns;
            for (auto& c : chords)
            {
                const double pitch = 24 + (c.root + 3) % 12 + 9.0;
                for (double s = 0; s < c.l; s += 8)
                {
                    ns.push_back ({ pitch, c.s + s, std::min (3.0, c.l - s), .9 });
                    if (s + 6 < c.l)
                        ns.push_back ({ pitch, c.s + s + 6, 2, .7 });
                }
            }
            p.notes = ns;
            how = "plays the root of each chord";
        }
        else
        {
            const bool drums = isDrum (p.ch) && isDrum (lead.ch);
            const auto ch = p.ch;
            p = lead;
            p.ch = ch;
            if (drums)
                p.roll = lead.roll;
            how = "plays the same as the " + nameOf (lead.ch);
        }
        p.roll = p.roll || ! p.notes.empty();
        write (p, r);
        show (p, r);
        cx.last = { idOf (p.ch) };
        r.say.add ("The " + nameOf (p.ch) + " " + how + " now, in " + p.patName() + ".");
        return true;
    }

    if (const auto m = match (t, L"^swap (\\w+(?: hats?)?) with (?:the )?(\\w+(?: hats?)?)( sounds?| patterns?| steps| hits)?$"); ! m.isEmpty())
        if (const auto a = targetsIn (m[1], S), b = targetsIn (m[2], S); a.list.size() == 1 && b.list.size() == 1 && idOf (a.list.front()) != idOf (b.list.front()))
        {
            const auto &x = a.list.front(), &y = b.list.front();
            if (m[3].contains ("sound"))
            {
                r.act ({ { "do", "sound" }, { "channel", idOf (x) }, { "sound", js::get (y, "type") } });
                r.act ({ { "do", "sound" }, { "channel", idOf (y) }, { "sound", js::get (x, "type") } });
                r.say.add ("The " + nameOf (x) + " and the " + nameOf (y) + " have each other's sound now.");
                return true;
            }
            auto p = partIn (x, model::curPat (S)), q = partIn (y, model::curPat (S));
            if (p.empty() && q.empty())
                return false;
            std::swap (p.ch, q.ch);
            write (p, r);
            write (q, r);
            show (p, r);
            r.say.add ("The " + nameOf (x) + " and the " + nameOf (y) + " have swapped what they play. Say \"swap the " + nameOf (x).toLowerCase() + " and " + nameOf (y).toLowerCase() + " sounds\" to swap the sounds instead.");
            return true;
        }
    // --- "add a drum fill"
    if (has (t, L"\\bfills?\\b") && ! has (t, L"\\bfill (it|this|that|them|the \\w+|out|in|up)\\b") && has (t, L"\\b(add|put|drums?|end|every|throw|need|want|give|with|drop)\\b"))
    {
        auto drums = targetsIn ("drums", S);
        if (drums.list.empty())
            return false;
        const auto pat = model::curPat (S);
        const int was = std::max (16, static_cast<int> (js::toNumber (js::get (pat, "len")))), len = was < 32 ? 64 : was;
        if (len != was)
            r.act ({ { "do", "patternLength" }, { "length", len } });
        std::vector<juce::var> hit; // what plays the fill: snare, else clap, tom or whatever there is
        for (auto* cat : { "Snares", "Toms", "Claps", "Percussion", "Rims & Snaps" })
            for (auto& c : drums.list)
                if (catOf (c) == cat && hit.size() < 2)
                    hit.push_back (c);
        for (auto& c : drums.list)
        {
            auto p = partIn (c, pat);
            const auto one = p.steps;
            p.len = len;
            p.steps.assign (static_cast<size_t> (len), 0.0);
            for (size_t i = 0; i < p.steps.size(); ++i)
                p.steps[i] = one[i % one.size()];
            if (p.roll)
                continue;
            const auto at = static_cast<size_t> (len - 8);
            const bool plays = std::any_of (hit.begin(), hit.end(), [&c] (auto& h) { return idOf (h) == idOf (c); });
            for (size_t i = 0; i < 8; ++i)
                if (plays && (hit.size() == 1 || idOf (hit[0]) == idOf (c)))
                    p.steps[at + i] = i == 1 || i == 4 ? 0 : .55 + .05 * static_cast<double> (i);
                else if (plays)
                    p.steps[at + i] = i == 1 || i == 4 ? .8 : 0;
                else if (i >= 4)
                    p.steps[at + i] = 0; // the rest makes room
            if (! p.empty())
                write (p, r);
        }
        if (hit.empty())
            r.act ({ { "do", "steps" }, { "channel", "snare" }, { "steps", String::repeatedString ("-", len - 8) + "5-67-89x" } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        cx.about (drums);
        r.say.add ("There's a drum fill in the last half bar" + (len != was ? String (", and the pattern is 4 bars long now so it comes round every four") : String()) + ". Say \"again\" for a busier end, or \"undo\".");
        return true;
    }

    if (has (t, L"\\bghost(ed|s)?\\b.*\\b(notes?|snares?|hits?)\\b|\\bghost(ed|s)?$") && has (t, L"\\bsnares?\\b") && targetsIn ("snare", S).list.empty())
    {
        r.act ({ { "do", "steps" }, { "channel", "snare" }, { "steps", "-------3-3-----3" } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("There was no snare, so I added one that plays only quiet ghost notes, between the main hits.");
        return true;
    }
    // --- what it's about
    const auto noBeat = replaced (has (t, L"\\b(drown|cover|overpower|overwhelm|dominat|mask)(s|ing|ed)?\\b") ? t.upToFirstOccurrenceOf (" drown", false, true) : t, L"\\bharmon(y|ies|i[sz]e)\\b|\\b(fit|match|go with|work with|clash with) the chords\\b|\\b(on|to|at) (the )?(beat|bar|step)s? ?\\d*|\\b(first|second|third|fourth|last|every|each) (beat|bar|step)s?\\b", L" ");
    auto tg = cx.resolve (noBeat, false);
    // ("change it": the last thing talked about)
    if (tg.list.empty() && tg.missing.isEmpty() && ! tg.master && ! cx.earlier.empty() && has (t, L"^(\\w+ )?(another|a different|a new|other)( (one|take|version|try))?$"))
        for (auto& id : cx.earlier)
            if (const auto c = model::chan (S, id); js::truthy (c))
                tg.list.push_back (c);
    // nothing talked about yet: "switch it up" is about the pattern
    const bool whole = cx.earlier.empty() && cx.last.empty() && ! cx.instead && targetsIn (noBeat, S).list.empty() && has (t, L"\\b(it|this|that|everything|beat|pattern|loop|groove|more|less|too)\\b");
    if (whole)
        tg = targetsIn ("everything", S);
    if (tg.master || tg.list.empty())
        return false;
    const bool named = ! targetsIn (noBeat, S).list.empty();
    std::vector<Part> parts;
    const auto pat = model::curPat (S);
    for (auto& c : tg.list)
        if (! isVocal (c) && js::get (c, "type").toString() != "audio")
            parts.push_back (partOf (c, S));
    if (parts.empty())
        return false;
    // the ones that play in the open pattern; else those that play at all
    const auto here = [&pat] (const Part& p) { return ! p.empty() && js::get (p.pat, "id") == js::get (pat, "id"); };
    if (std::any_of (parts.begin(), parts.end(), here))
        std::erase_if (parts, [&here] (auto& p) { return ! here (p); });
    else if (std::any_of (parts.begin(), parts.end(), [] (auto& p) { return ! p.empty(); }))
    {
        std::erase_if (parts, [] (auto& p) { return p.empty(); });
        if (tg.drums)
            std::erase_if (parts, [first = js::get (parts.front().pat, "id")] (auto& p) { return js::get (p.pat, "id") != first; });
    }
    const bool blank = parts.front().empty();
    const bool drum = std::all_of (parts.begin(), parts.end(), [] (auto& p) { return isDrum (p.ch); });
    const bool melodic = std::all_of (parts.begin(), parts.end(), [] (auto& p) { return melodicCats().contains (catOf (p.ch)) || p.roll; }) && ! drum;
    const auto who = [&]
    {
        Targets x;
        if (whole)
            return String ("the pattern");
        x.drums = tg.drums;
        for (auto& p : parts)
            x.list.push_back (p.ch);
        return x.names();
    }();
    const String subject = who.startsWith ("the ") ? "The" + who.substring (3) : who;
    const bool many = who == "the drums" || who.contains (" and ");
    const String where = js::get (parts.front().pat, "id") == js::get (pat, "id") ? String() : " in the pattern " + parts.front().patName();
    const auto done = [&] (const String& say)
    {
        for (auto& p : parts)
            write (p, r);
        show (parts.front(), r);
        cx.last.clear();
        for (auto& p : parts)
            cx.last.push_back (idOf (p.ch));
        r.say.add (say);
        return true;
    };
    const bool soundWord = has (t, L"\\b(sound|sample|instrument|preset|patch|timbre)\\b(?! (bad|off|weird|like|more|less|better|good|awful|wrong|too|so|a))") || has (t, L"\\b(kick|snare|clap|hat|808|bass|lead|pad) (sound|sample)s?\\b");
    const bool partWord = has (t, L"\\b(patterns?|rhythms?|grooves?|notes?|hits|steps|line|part|sequence|placements?)\\b");
    const bool dislike = has (t, hateRe);
    const bool change = has (t, changeRe) || has (t, L"\\b(change|switch|swap|fix|replace|redo) (it|them|that|this)\\b");
    const bool other = has (t, otherRe) && has (t, L"^(make|give|get|try|want|use|need|i want|i need|find|pick|choose|let|have|do|do an?|i'?d like|can i|different|another|other|hear|put)\\b");
    const bool compared = drum && ! tg.drums && has (t, L"^(i (need|want)|need|want|give me|get me|find me|use|try|pick|choose|find)\\b.* an? (\\w+ )?(hard|soft|deep|punchi|fatt|bigg|short|tight|clean|crisp|bright|dark|warm|heavi|loud|long|snappi|dirti)er\\b");
    const auto toWhat = match (t, L"\\b(?:to|into|for|with|as) (something|anything|one|an? )\\s*(.*)$");
    const auto takeSound = [&] (const String& words)
    {
        if (tg.all && ! soundWord)
            return false; // ("everything sounds messy")
        juce::StringArray said;
        for (auto& p : parts)
        {
            const auto id = otherSound (p.ch, words, w.rnd, w.tried);
            if (id.isEmpty())
                continue;
            r.act ({ { "do", "sound" }, { "channel", idOf (p.ch) }, { "sound", id } });
            said.add ("the " + nameOf (p.ch) + " plays " + soundNameOf (id));
        }
        if (said.isEmpty())
            return false;
        cx.last.clear();
        for (auto& p : parts)
            cx.last.push_back (idOf (p.ch));
        const auto s = said.joinIntoString (", ");
        r.say.add (s.substring (0, 1).toUpperCase() + s.substring (1) + " now, with the same " + (parts.front().roll ? "notes" : "hits") + ". Say \"again\" for another one, or name a sound: \"make it a piano\".");
        return true;
    };

    if (whole && (blank || soundWord || partWord || dislike || ! (has (t, varyRe) || has (t, L"\\b(simpler?|simplif(y|ied)|minimal|busier|complex|complicated|busy|empty|sparse|full(er)?|crowded|cluttered|going on|breathe|space|notes?|different|alive|natural|key|tune|humani[sz]e|human|robotic|stiff|mechanical)\\b") || (change && t.length() < 14))) )
        return false;
    // --- another sound: "change the lead's sound", "pick a better kick", "the hats are trash"
    const bool adding = has (t, L"^(add|put|throw|insert|include|bring in|drop in|layer)\\b");
    if (! adding && soundWord && (change || other || dislike || has (t, L"\\b(something|anything) \\w+")))
        return takeSound (t);
    if (! adding && ! percentish && ! toWhat.isEmpty() && (toWhat[1] == "something" || toWhat[1] == "anything" || toWhat[1] == "one") && (change || has (t, L"^(turn|make)\\b")))
        if (! has (toWhat[2], L"\\b(sad(der)?|happ(y|ier)|jazz(y|ier)|emotional|simple[r]?|catch(y|ier)|bus(y|ier)|complex|else|different|new)\\b") || drum)
            return takeSound (t);
    if (! adding && ! whole && ! partWord && drum && ! tg.drums && (dislike || other || compared || (change && toWhat.isEmpty() && ! has (t, L"\\b(up|to|into|for|with|on|at)\\b"))) && ! has (t, varyRe) && ! regionIn (t, parts.front().len))
        return takeSound (t);

    // --- in time: earlier, later
    if (! blank && has (t, L"\\b(shift|nudge|move|push|slide|offset|bring|start|play|hit|come in|drag|pull)\\b.*\\b(left|right|earlier|later|back|forwards?|ahead|over)\\b|\\b(earlier|later)\\b"))
        if (auto m = match (t, L"\\b(\\d+|an?|one|half an?) (steps?|beats?|bars?|notch(?:es)?|sixteenths?|eighths?)\\b"); m.isEmpty() ? (m = { "", "", "" }, true) : true)
          if ((m[2].isNotEmpty() || has (t, L"\\b(earlier|later|notes)\\b")) && ! has (t, L"\\b(pan|speaker|ear|side|louder|quieter|mix|octaves?|up|down)\\b"))
        {
            const double unit = m[2].startsWith ("beat") ? 4 : m[2].startsWith ("bar") ? 16 : m[2].startsWith ("eighth") ? 2 : 1;
            const double n = (m[1].startsWith ("half") ? .5 : std::max (1, m[1].getIntValue())) * unit;
            const bool early = has (t, L"\\b(left|earlier|back|ahead)\\b") && ! has (t, L"\\b(right|later|forwards?)\\b");
            for (auto& p : parts)
            {
                for (auto& x : p.notes)
                    x.s = std::fmod (x.s + (early ? -n : n) + p.len * 4, p.len);
                for (auto& x : p.notes)
                    x.l = std::min (x.l, p.len - x.s);
                const int k = static_cast<int> (std::round (n)) % p.len;
                if (! p.roll)
                    std::rotate (p.steps.begin(), early ? p.steps.begin() + k : p.steps.end() - k, p.steps.end());
            }
            return done ("Moved " + who + " " + String (n) + (n == 1 ? " step " : " steps ") + (early ? "earlier" : "later") + where + ".");
        }

    if (const auto m = match (t, L"^(?:move|shift|put|change) .*\\b(?:to|on|onto) (?:the )?(first|second|third|fourth|last|1st|2nd|3rd|4th) (beat|step)\\b"); ! m.isEmpty() && drum && ! tg.drums && ! parts.front().roll)
    {
        const int n = m[1].startsWith ("f") && m[1] != "fourth" ? 1 : m[1].startsWith ("1") ? 1 : m[1].startsWith ("s") || m[1].startsWith ("2") ? 2 : m[1].startsWith ("t") || m[1].startsWith ("3") ? 3 : m[1] == "last" && m[2] == "step" ? 16 : 4;
        for (auto& p : parts)
            for (size_t i = 0; i < p.steps.size(); ++i)
                p.steps[i] = static_cast<int> (i % 16) == (m[2] == "beat" ? (n - 1) * 4 : n - 1) ? 1 : 0;
        return done ("The" + who.substring (3) + " hits on " + m[2] + " " + String (n) + " of each bar" + where + ".");
    }
    if (! whole && ! adding && has (t, L"^(make|i want|turn)\\b.*\\b(more )?(real|realistic|live|acoustic|organic|natural|synthetic|electronic)$"))
        if (takeSound (t))
            return true;
    if (const auto st = stepsIn (t); st && drum && ! blank && has (t, L"\\b(louder|quieter|softer|accent(ed|s)?|harder|emphasi[sz]e)\\b"))
    {
        const auto mask = maskOf (st->first);
        const bool up = ! has (t, L"\\b(quieter|softer)\\b");
        int n = 0;
        for (auto& p : parts)
            for (size_t i = 0; i < p.steps.size(); ++i)
                if (p.steps[i] > 0)
                {
                    const bool there = mask[i % mask.size()] > 0;
                    n += there;
                    p.steps[i] = up ? (there ? 1.0 : std::min (p.steps[i], .7)) : there ? std::max (.25, p.steps[i] * .55) : p.steps[i];
                }
        if (n > 0)
            return done ("The hits of " + who + " " + st->second + " are " + (up ? "louder" : "quieter") + " than its others now" + where + ".");
    }
    // --- hits on given steps: "add a kick on step 11", "remove the snare on beat 4"
    if (const auto st = stepsIn (t); st && drum && ! tg.drums && ! has (t, L"\\brolls?\\b"))
    {
        const bool off = has (t, L"^(remove|delete|take|cut|drop the|lose|get rid of|erase|skip|no|leave out|mute|kill|clear)\\b");
        const bool more = has (t, L"^(add|another|also|extra|throw in|include|i want another|give me another)\\b|\\b(too|also|as well|extra|another)\\b") && ! has (t, L"\\b(every|each|all|quarter|eighth|sixteenth|8th|16th|1/\\d+|off.?beats?|floor)\\b");
        if (blank || ! (off || more) || parts.front().roll)
            return false; // (set as told: stepsCommand)
        const auto mask = maskOf (st->first);
        for (auto& p : parts)
            for (size_t i = 0; i < p.steps.size(); ++i)
                if (mask[i % mask.size()] > 0)
                    p.steps[i] = off ? 0 : 1;
        return done (off ? "No more " + who.fromFirstOccurrenceOf ("the ", false, false) + " " + st->second + where + "." : "Added a hit of " + who + " " + st->second + where + ". Its other hits stay.");
    }
    if (blank)
    {
        // it plays nothing anywhere yet: changing it means writing it
        if (! melodic || ! (change || other || dislike || has (t, varyRe)) || ! toWhat.isEmpty() || has (t, L"\\b(to|into|for|with)\\b"))
            return false;
        const String kind = isBass (parts.front().ch) ? "bass" : catOf (parts.front().ch) == "Pads" || has (t, L"\\bchords?\\b") ? "chords" : "melody";
        r.act ({ { "do", "notes" }, { "channel", idOf (parts.front().ch) }, { "notes", w.notes (kind, raw, S, parts.front().len) } });
        r.act ({ { "do", "open" }, { "window", "roll" } });
        cx.last = { idOf (parts.front().ch) };
        r.say.add ("The " + nameOf (parts.front().ch) + " had nothing to play yet, so I wrote it something in this pattern. Say \"again\" for another take.");
        return true;
    }

    // --- "arpeggiate the chords", "make the chords play on every beat"
    if (melodic && isChordal (parts.front()) && has (t, L"\\b(arp|arps|arpeggios?|arpeggiat\\w*|broken chords?|one (note )?(at a time|by one))\\b"))
    {
        for (auto& p : parts)
        {
            std::map<double, std::vector<Note>> at;
            for (auto& n : p.notes)
                at[n.s].push_back (n);
            std::vector<Note> ns;
            const double step = has (t, L"\\b(fast|16ths?|quick)\\b") ? 1 : 2;
            for (auto it = at.begin(); it != at.end(); ++it)
            {
                const double end = std::next (it) == at.end() ? p.len : std::next (it)->first;
                auto& c = it->second;
                const size_t round = c.size() > 2 ? 2 * c.size() - 2 : c.size();
                size_t k = 0;
                for (double s = it->first; s < end; s += step, ++k)
                {
                    const size_t i = k % round;
                    auto n = c[i < c.size() ? i : round - i];
                    n.s = s;
                    n.l = std::min (step, end - s);
                    ns.push_back (n);
                }
            }
            p.notes = ns;
        }
        return done ("The chords of " + who + where + " are played one note after the other now, up and down, an arpeggio.");
    }
    if (const auto st = stepsIn (t); st && melodic && named && ! has (t, L"^(add|put an?|write)\\b"))
    {
        const auto mask = maskOf (st->first);
        for (auto& p : parts)
        {
            std::map<double, std::vector<Note>> at;
            for (auto& n : p.notes)
                at[n.s].push_back (n);
            std::vector<double> on;
            for (int i = 0; i < p.len; ++i)
                if (mask[static_cast<size_t> (i) % mask.size()] > 0)
                    on.push_back (i);
            std::vector<Note> ns;
            for (size_t i = 0; i < on.size() && ! at.empty(); ++i)
            {
                auto it = at.upper_bound (on[i]);
                if (it != at.begin())
                    --it;
                for (auto n : it->second)
                {
                    n.s = on[i];
                    n.l = std::min (4.0, (i + 1 < on.size() ? on[i + 1] : p.len) - on[i]);
                    ns.push_back (n);
                }
            }
            if (! ns.empty())
                p.notes = ns;
        }
        return done (subject + (many ? " play " : " plays ") + "" + st->second + " now" + where + ", with the notes it had.");
    }
    // --- one bit of it: "change the ending of the lead", "delete the last two notes"
    if (auto g = regionIn (t, parts.front().len); g && ! has (t, L"\\b(rolls?|louder|quieter|reverb|delay|fade|volume)\\b|^(put|place|add|use|drop)\\b.*\\b(song|playlist|arrangement)\\b"))
    {
        if (g->to <= g->from)
        {
            r.say.add ("There is no " + g->say + " in the pattern: " + who + (many ? " play in " : " plays in ") + parts.front().patName() + ", which is " + String (parts.front().len / 16) + (parts.front().len > 16 ? " bars" : " bar") + " long. Say \"make the pattern 4 bars\" for more room. In the song, delete its blocks at that bar in the playlist (F5).");
            return true;
        }
        for (auto& p : parts)
            fixed (*g, p);
        // "change the last chord to G"
        if (const auto to = match (raw, L"\\b(?:to|into|with) (?:an? )?([A-Ga-g](?:#|b)?(?:maj7|maj9|maj|min7|min|m7|m9|m|7|9|dim7|dim|aug|sus2|sus4|add9|6)?)(?: (minor|major))?(?: chord)?$"); ! to.isEmpty() && parts.front().roll)
        {
            const auto name = to[1].substring (0, 1).toUpperCase() + to[1].substring (1) + (to[2] == "minor" ? "m" : "");
            auto& p = parts.front();
            std::vector<Note> chord;
            double mean = 0;
            for (auto& v : w.notes ("chords", "chords " + name + " " + name, S, 32))
                if (const auto* a = v.getArray(); a != nullptr && a->size() >= 4 && js::toNumber ((*a)[1]) < 1)
                    chord.push_back ({ js::toNumber ((*a)[0]), g->from, g->to - g->from, js::toNumber ((*a)[3]) });
            for (auto& n : p.notes)
                mean += n.p / static_cast<double> (p.notes.size());
            if (chord.size() >= 3)
            {
                cutOut (p, g->from, g->to);
                const double at = chord[chord.size() / 2].p;
                for (auto& n : chord)
                    n.p = range (n.p + 12 * std::round ((mean - at) / 12));
                p.notes.insert (p.notes.end(), chord.begin(), chord.end());
                std::sort (p.notes.begin(), p.notes.end(), [] (auto& a, auto& b) { return a.s != b.s ? a.s < b.s : a.p < b.p; });
                return done ("Changed " + g->say + " of " + who + where + " to " + name + ".");
            }
        }
        if (has (t, L"^(delete|remove|cut|erase|clear|drop|take (out|away|off)|lose|get rid of|mute|trim|chop off|leave out|empty|no)\\b") || has (t, L"\\b(shorter|earlier|leave (a )?(space|gap|room)|silent|silence|empty)\\b"))
        {
            for (auto& p : parts)
                cutOut (p, g->from, g->to);
            return done ("Took out " + g->say + " of " + who + where + ".");
        }
        if (has (t, L"\\b(busier|more notes|more complex|add (some|more|a few|another)? ?notes?)\\b"))
        {
            for (auto& p : parts)
            {
                auto in = p, rest = p;
                std::erase_if (in.notes, [&] (auto& n) { return n.s < g->from || n.s >= g->to; });
                std::erase_if (rest.notes, [&] (auto& n) { return n.s >= g->from && n.s < g->to; });
                if (! p.roll)
                {
                    newStretch (p, *g, sc, w.rnd);
                    continue;
                }
                busier (in, sc, 2, w.rnd);
                rest.notes.insert (rest.notes.end(), in.notes.begin(), in.notes.end());
                p = rest;
            }
            return done ("More happens in " + g->say + " of " + who + where + " now.");
        }
        const bool only = besidesNames (replaced (t, L"\\b(end|ending|last|first|part|bit|bar|beginning|start)\\b", L" "), S).isEmpty(); // "the lead ending"
        if (only || change || other || dislike || has (t, varyRe) || has (t, L"\\b(change|different|better|resolve|improve|vary|new|fix|alternate|variation|end(s)? (on|differently|better|higher|lower|with)|something else|(go|goes|going|rise|rises|fall|falls|climb|climbs) (up|down)?)\\b|\\b(rise|fall|climb|higher|lower)\\b"))
        {
            g->way = has (t, L"\\b(up|rises?|rising|climbs?|higher|ascend\\w*)\\b") && ! has (t, L"\\b(change|switch|mix|spice) .*\\bup\\b") ? 1 : has (t, L"\\b(down|falls?|falling|lower|descend\\w*)\\b") ? -1 : 0;
            g->home = has (t, L"\\b(root|tonic|home|resolves?|key note|first note of the (key|scale))\\b");
            const auto was = parts;
            for (int tries = 0; tries < 8; ++tries)
            {
                parts = was;
                for (auto& p : parts)
                    newStretch (p, *g, sc, w.rnd);
                if (! samePart (parts.front(), was.front()))
                    break;
            }
            return done ("Changed " + g->say + " of " + who + where + "; the rest is as it was. Say \"again\" for another one, or \"undo\".");
        }
    }

    // --- rolls and ghost notes
    if (has (t, L"\\broll(s|ing|ed)?\\b") && drum)
    {
        for (auto& p : parts)
        {
            const auto g = regionIn (t, p.len);
            const double size = has (t, L"\\b(long|big|whole bar|full bar|build)\\b") ? 16 : 4;
            if (g)
                roll (p, std::max (g->from, g->to - size), g->to);
            else
                for (int bar = p.len > 32 ? 32 : 16; bar <= p.len; bar += p.len > 32 ? 32 : 16)
                    roll (p, bar - size, bar);
        }
        return done ("Added a roll at the end of " + who + where + ": it gets louder into the next bar. Its other hits stay.");
    }
    if (has (t, L"\\bghost(ed|s)?\\b") && drum)
    {
        for (auto& p : parts)
            for (int bar = 0; bar < p.len && ! p.roll; bar += 16)
                for (int i : { 7, 9, 15 })
                    if (auto& x = p.steps[static_cast<size_t> (std::min (p.len - 1, bar + i))]; x <= 0)
                        x = .3;
        return done ("Added quiet ghost notes to " + who + where + ", between its main hits.");
    }

    // --- backwards, upside down
    if (has (t, L"\\b(reverse[ds]?|backwards?|retrograde)\\b") && ! soundWord)
    {
        for (auto& p : parts)
        {
            for (auto& n : p.notes)
                n.s = std::max (0.0, p.len - n.end());
            std::reverse (p.steps.begin(), p.steps.end());
        }
        return done (subject + (many ? " play " : " plays ") + "backwards" + where + " now: the last note comes first.");
    }
    if (has (t, L"\\b(invert(ed)?|upside.?down|inversion|mirror(ed)?)\\b") && melodic)
    {
        for (auto& p : parts)
        {
            if (isChordal (p))
            {
                std::set<double> seen;
                for (auto& n : p.notes)
                    if (seen.insert (n.s).second)
                        n.p = range (n.p + 12);
                continue;
            }
            const int first = p.notes.empty() ? 0 : sc.degree (p.notes.front().p);
            for (auto& n : p.notes)
                n.p = range (sc.pitch (std::max (0, 2 * first - sc.degree (n.p))));
        }
        return done ("Turned " + who + " upside down" + where + ": where it went up it goes down, still in the key.");
    }

    // --- harmony
    if (melodic && has (t, L"\\b(harmony|harmonies|harmoni[sz]e[ds]?|in (thirds|fifths|octaves)|(add|with) (an? |some )?(thirds?|fifths?|octaves?))\\b") && ! has (t, L"\\b(up|down) an? octave\\b"))
    {
        const bool oct = has (t, L"\\boctaves?\\b"), fifth = has (t, L"\\bfifths?\\b"), under = has (t, L"\\b(below|under|low(er)?)\\b");
        for (auto& p : parts)
        {
            auto more = p.notes;
            for (auto& n : more)
            {
                n.p = range (oct ? n.p + (under ? -12 : 12) : sc.moved (n.p, (fifth ? 4 : 2) * (under ? -1 : 1)));
                n.v *= .75;
            }
            p.notes.insert (p.notes.end(), more.begin(), more.end());
        }
        return done ("Added a second voice to " + who + where + ", " + (oct ? "an octave " : fifth ? "a fifth " : "a third ") + (under ? "below" : "above") + " every note and in the key.");
    }

    if (melodic && has (t, L"\\b(add|with|make|use|turn)\\b.*\\b(7ths?|9ths?|sevenths?|ninths?)\\b") && isChordal (parts.front()))
    {
        const bool nine = has (t, L"\\b(9ths?|ninths?)\\b");
        for (auto& p : parts)
        {
            const auto chords = chordsOf (S, p.pat);
            std::map<double, Note> top;
            for (auto& n : p.notes)
                top[n.s] = n;
            for (auto& [s, n] : top)
            {
                int root = juce::roundToInt (n.p) % 12;
                for (auto& c : chords)
                    if (c.s <= s)
                        root = c.root;
                auto x = n;
                x.p = sc.moved (root + 12 * std::floor ((n.p - root) / 12), nine ? 8 : 6);
                while (x.p < n.p - 6)
                    x.p += 12;
                if (std::none_of (p.notes.begin(), p.notes.end(), [&x] (auto& o) { return o.s == x.s && o.p == x.p; }))
                    p.notes.push_back (x);
            }
        }
        return done (String (nine ? "Added the ninth" : "Added the seventh") + " to each chord of " + who + where + ", for a warmer, jazzier sound.");
    }
    // --- fitting the key, and the grid
    if ((melodic || (whole && std::any_of (parts.begin(), parts.end(), [] (auto& p) { return p.roll; }))) && has (t, L"\\b(out of (key|tune)|off.?key|wrong (notes?|key)|in(to)? (the )?(right |same )?(key|tune)|clash(es|ing)?|dissonan(t|ce)|(doesn'?t|don'?t|not) (fit|match|go|work)( together| with)?|fix the notes|sour|to the key|fit the key)\\b"))
    {
        int n = 0;
        for (auto& p : parts)
            for (auto& x : p.notes)
                if (! sc.has (x.p))
                {
                    x.p = sc.has (x.p - 1) ? x.p - 1 : x.p + 1;
                    ++n;
                }
        const auto k = songKey (S);
        const auto key = model::noteNames()[static_cast<size_t> (k.root)] + " " + k.scale;
        if (n > 0)
            return done ("Moved " + String (n) + (n == 1 ? " note of " : " notes of ") + who + " into " + key + where + ".");
        cx.about (tg);
        r.say.add ("Every note of " + who + " is in " + key + " already. If it still sounds off, say \"change " + who + "\" for other notes, or \"make " + who + " simpler\".");
        return true;
    }
    if (named && has (t, L"\\b(quanti[sz]e|on (the )?grid|in time|tighten( up)? the timing|line up)\\b"))
    {
        for (auto& p : parts)
            for (auto& n : p.notes)
                n.s = std::min (p.len - 1.0, std::round (n.s));
        return done ("Every note of " + who + " starts exactly on a step now" + where + ".");
    }

    // --- higher, lower
    const bool volumeWord = has (t, L"\\b(volume|loud(er)?|quiet(er)?|level|gain|mix)\\b");
    if (! volumeWord && ! percentish && has (t, L"\\b(higher|lower|deeper|too (high|low|deep)|high.?pitched|low.?pitched)\\b") && ! has (t, L"\\b(lower|low|higher|high) (the|my|end|freq|pass)\\b|^(lower|raise)\\b|\\b(octaves?|semi.?tones?|pitch|tune|reverb|delay|pan|cut|eq|highs|lows)\\b"))
    {
        const bool up = has (t, L"\\b(higher|too (low|deep)|high.?pitched)\\b");
        if (melodic)
        {
            for (auto& p : parts)
                for (auto& n : p.notes)
                    n.p = range (n.p + (up ? 12 : -12));
            return done ("Moved the notes of " + who + " an octave " + (up ? "up" : "down") + where + ".");
        }
        for (auto& p : parts)
            r.act ({ { "do", "mix" }, { "channel", idOf (p.ch) }, { "tune", std::clamp (cx.value (p.ch, "tune", 0) + (up ? 3 : -3) * amt, -24.0, 24.0) } });
        cx.about (tg);
        r.say.add ("Tuned " + who + (up ? " higher." : " deeper."));
        return true;
    }
    if (const auto m = match (t, L"\\b(?:(up|down) (\\d+|an?|one)|(\\d+|an?|one)) (?:scale )?(steps?|notes?|degrees?|tones?)(?: (up|down|higher|lower))?\\b"); melodic && ! m.isEmpty() && (m[1] + m[5]).isNotEmpty())
    {
        const bool up = m[1] == "up" || m[5] == "up" || m[5] == "higher";
        const int n = std::clamp (std::max (1, (m[2] + m[3]).getIntValue()), 1, 14);
        for (auto& p : parts)
            for (auto& x : p.notes)
                x.p = range (sc.moved (x.p, up ? n : -n));
        return done ("Moved " + who + " " + String (n) + (n == 1 ? " note " : " notes ") + (up ? "up" : "down") + " the scale" + where + ", so it stays in the key.");
    }

    // --- faster, slower (one part of the song; "faster" alone is the tempo)
    if (named && ! tg.all && has (t, L"\\b(faster|slower|too (fast|slow)|double.?(time|speed)|half.?(time|speed)|twice as (fast|slow)|half as fast|speed .*\\bup|slow .*\\bdown)\\b") && ! has (t, L"\\b(attack|release|glide|fade)\\b"))
    {
        const bool fast = has (t, L"\\b(faster|too slow|double.?(time|speed)|twice as fast|speed .*\\bup)\\b");
        for (auto& p : parts)
        {
            if (p.roll || fast)
                speed (p, fast);
            else
                sparser (p, 1);
            if (! p.roll && fast && Cats { "Hats", "Percussion" }.contains (catOf (p.ch)))
                busier (p, sc, 1, w.rnd);
        }
        return done (subject + (many ? " play " : " plays ") + (fast ? "twice as fast" : "half as fast") + where + ". The tempo is the same.");
    }

    // --- long and short notes
    if (melodic && has (t, L"\\b(notes?\\b.*\\b(long(er)?|short(er)?|hold|sustain)|(long(er)?|short(er)?) notes?|staccato|legato|chopp(y|ier)|stabby|plucky|hold|connected|smooth(er|ly)? (transitions?|notes?)|let .* ring)\\b") && ! has (t, L"\\b(first|last) notes?\\b"))
    {
        const bool shorter = has (t, L"\\b(short(er)?|staccato|chopp(y|ier)|stabby|plucky|too long)\\b") && ! has (t, L"\\btoo short\\b");
        for (auto& p : parts)
            for (auto& n : p.notes)
            {
                double next = p.len;
                for (auto& x : p.notes)
                    if (x.s > n.s)
                    {
                        next = x.s;
                        break;
                    }
                n.l = shorter ? std::max (.5, n.l * (amt > 1 ? .25 : .5)) : std::max (n.l, next - n.s);
            }
        return done (shorter ? "Made the notes of " + who + " short, with air between them" + where + "." : "Each note of " + who + " is held until the next one now" + where + ".");
    }

    // --- how many
    static constexpr auto manyDrums = L"(kicks|snares|claps|hats|hi.?hats|percs|toms|shakers|cymbals|crashes|rims|snaps|hits|notes|steps|drums)";
    const bool fewer = has (t, (std::wstring (L"\\b(fewer|(way |much |a lot |a bit |a little )?less|not (so|as) many|too many|half (of )?(the|my)|remove (some|half|a few)( of)?|take (out|away) (some|half|a few)( of)?|cut (some|half|a few)( of)?|delete (some|half|a few)( of)?|thin out)\\b.*\\b") + manyDrums + L"\\b").c_str())
                    || has (t, L"\\b(simple[r]?|simplif(y|ied)|sparser?|minimal(ist)?|less (busy|complex|complicated|going on|cluttered|crowded)|too (busy|complex|complicated|much going on|crowded|cluttered|messy)|strip(ped)? (down|back)|thin(ned)? out|calm(er)? down|more (space|room|gaps|air)|breathe)\\b");
    const bool more = has (t, (std::wstring (L"\\b(more|extra|not enough|too few|add some|add more|double (up )?(the|my))\\b.*\\b") + manyDrums + L"\\b").c_str())
                   || has (t, L"\\b(busier|more (complex|complicated|intricate|advanced|detailed?|busy|going on|full)|too (simple|empty|sparse|basic|few)|(needs?|has) more going on|fill (it|this|that|them|the \\w+)( in| out| up)?|denser|fuller (rhythm|pattern|groove)|go(es)? (crazy|wild|nuts|insane|ham))\\b");
    if ((fewer || more) && ! has (t, L"\\b(reverb|delay|echo|drive|swing|width|bass (on|in|to)|treble|highs|lows)\\b") && ! percentish)
    {
        const auto was = parts;
        for (auto& p : parts)
            if (fewer)
            {
                if (! tg.drums || ! Cats { "Snares", "Claps" }.contains (catOf (p.ch))) // (the backbeat holds a beat together)
                    sparser (p, amt);
            }
            else if (! tg.drums || ! Cats { "Snares", "Claps", "Cymbals" }.contains (catOf (p.ch)))
                busier (p, sc, amt, w.rnd);
        if (std::equal (parts.begin(), parts.end(), was.begin(), samePart))
        {
            r.say.add (fewer ? subject + " can't get much simpler. Say \"clear " + who + "\" to empty it." : subject + " is full already: there's a hit everywhere one fits.");
            return true;
        }
        return done (fewer ? "Thinned out " + who + where + ": the strongest beats are left. Say \"again\" to take out more." : "Gave " + who + (parts.front().roll ? " more notes" : " more hits") + where + ". Say \"again\" for even more.");
    }

    // --- played by a person
    if ((named || whole) && has (t, L"\\b(humani[sz]e|more human|less robotic|robotic|stiff|mechanical|dynamics?|dynamic|velocit(y|ies)|more (natural|real(istic)?|alive|groove)|feel)\\b") && ! dislike)
    {
        for (auto& p : parts)
        {
            for (auto& n : p.notes)
                n.v = std::clamp ((weightOf (juce::roundToInt (n.s)) >= 3 ? .88 : .7) + (w.rnd.nextDouble() - .5) * .2, .3, 1.0);
            for (size_t i = 0; i < p.steps.size(); ++i)
                if (p.steps[i] > 0)
                    p.steps[i] = std::clamp ((weightOf (static_cast<int> (i)) >= 3 ? .95 : .62) + (w.rnd.nextDouble() - .5) * .2, .3, 1.0);
        }
        return done ("The hits of " + who + " are no longer all equally loud: the main beats stand out and the ones between are softer" + where + ", as when someone plays it.");
    }

    // --- a variation, or a new take
    const bool vari = has (t, varyRe) || (whole && (change || other || has (t, L"\\bdifferent\\b")));
    if (vari && ! percentish)
    {
        const auto was = parts;
        for (int tries = 0; tries < 8; ++tries)
        {
            parts = was;
            for (auto& p : parts)
                if (! tg.drums || ! Cats { "Snares", "Claps", "Cymbals" }.contains (catOf (p.ch)))
                    vary (p, sc, amt, w.rnd);
            if (! std::equal (parts.begin(), parts.end(), was.begin(), samePart))
                break;
        }
        return done ("Changed " + who + " up a little" + where + ": you'll still recognise it, but some " + (parts.front().roll ? "notes" : "hits") + " are different. Say \"again\" for more change, \"write it from scratch\" for something new, or \"undo\".");
    }
    const bool scratch = has (t, L"\\b(from scratch|completely|totally|start over|all over)\\b");
    const auto chordNames = match (raw, L"((?:\\b[A-G](?:#|b)?(?:maj7|maj|min7|min|m7|m|7|dim|aug|sus2|sus4|add9|6)?(?![a-z])[ ,>-]*){2,})$");
    if (tg.drums && (change || other || dislike || scratch))
    {
        // another groove, at the tempo of the song
        const double bpm = js::toNumber (js::get (S, "bpm"));
        auto g = w.groove (t);
        for (int i = 0; ! g || (i < 24 && ! w.groove (t) && std::abs (g->bpm - bpm) > 25); ++i)
            g = w.groove ({});
        for (auto& p : parts)
        {
            p.notes.clear();
            p.roll = false;
            std::fill (p.steps.begin(), p.steps.end(), 0.0);
        }
        const int len = parts.front().len;
        std::set<String> played;
        for (auto& [sound, st] : g->parts)
        {
            const auto in = targetsIn (sound == "openhat" ? String ("open hat") : sound, S);
            const auto id = in.list.empty() ? sound : idOf (in.list.front());
            r.act ({ { "do", "steps" }, { "channel", id }, { "pattern", js::get (parts.front().pat, "id") }, { "steps", String::repeatedString (st, (len + 15) / 16).substring (0, len) } });
            played.insert (id);
        }
        for (auto& p : parts)
            if (played.count (idOf (p.ch)) == 0)
                write (p, r);
        r.act ({ { "do", "open" }, { "window", "rack" } });
        cx.about (tg);
        r.say.add ("New drums" + where + ": a " + g->tag + " groove at the song's tempo. Say \"again\" for another, or \"undo\" to get the old ones back.");
        return true;
    }
    if (change || other || dislike || scratch)
    {
        if (! toWhat.isEmpty() && toWhat[1] != "something" && toWhat[1] != "anything" && ! has (toWhat[2], otherRe))
            return false; // ("change the lead to a flute")
        if (chordNames.isEmpty() && has (t, L"\\b(to|into|with|for) (?!something|anything|(an?|the) (different|new|better|other))\\w+") && ! has (t, L"\\bfor (the|my)\\b"))
            return false;
        const auto was = parts;
        for (auto& p : parts)
        {
            if (! p.roll)
            {
                vary (p, sc, 2, w.rnd);
                vary (p, sc, 2, w.rnd);
                continue;
            }
            const bool ch = isChordal (p) || has (t, L"\\bchords?\\b");
            const String kind = has (t, L"\\barp") ? "arp" : ch ? "chords" : isBass (p.ch) ? "bass" : "melody";
            double old = 0;
            for (auto& n : p.notes)
                old += n.p / static_cast<double> (p.notes.size());
            const auto before = p;
            for (int tries = 0; tries < 10; ++tries)
            {
                p.notes.clear();
                for (auto& v : w.notes (kind, raw, S, p.len))
                    if (const auto* a = v.getArray(); a != nullptr && a->size() >= 4)
                        p.notes.push_back ({ js::toNumber ((*a)[0]), js::toNumber ((*a)[1]), js::toNumber ((*a)[2]), js::toNumber ((*a)[3]) });
                double mean = 0;
                for (auto& n : p.notes)
                    mean += n.p / std::max (1.0, static_cast<double> (p.notes.size()));
                for (auto& n : p.notes) // where the old part was
                    n.p = range (n.p + 12 * std::round ((old - mean) / 12));
                std::sort (p.notes.begin(), p.notes.end(), [] (auto& a, auto& b) { return a.s != b.s ? a.s < b.s : a.p < b.p; });
                if (! samePart (p, before))
                    break;
            }
        }
        const auto k = songKey (S);
        const auto key = model::noteNames()[static_cast<size_t> (k.root)] + " " + k.scale;
        const bool roll = parts.front().roll;
        return done (roll ? "Wrote new notes for " + who + where + (chordNames.isEmpty() ? " in " + key : String()) + ". Say \"again\" for another take, \"change the ending\" to keep the rest, \"change the sound\" for another instrument, or \"undo\"."
                          : "Gave " + who + " another rhythm" + where + ". Say \"again\" for another, \"change the sound\" for another sample, or \"undo\".");
    }
    return false;
}

// ---------------------------------------------------------------------------
namespace
{
enum Role { drums, bass, chords, lead };
Role roleOf (const juce::var& c, const Part& p)
{
    if (isDrum (c) || catOf (c) == "FX")
        return drums;
    if (isBass (c))
        return bass;
    return isChordal (p) || catOf (c) == "Pads" || catOf (c) == "Chords & Stabs" ? chords : lead;
}
struct Source
{
    juce::var pat;           // a pattern that has the part
    juce::StringArray clear; // the channels to take out of a copy of it; none: it can be used as it is
    int len = 16;
};
// where the song's drums, bass, chords and melody are
std::map<int, Source> sources (const juce::var& S)
{
    std::map<int, Source> out;
    std::vector<juce::var> pats { model::curPat (S) };
    if (const auto* all = js::get (S, "patterns").getArray())
        for (auto& p : *all)
            if (js::get (p, "id") != js::get (pats.front(), "id"))
                pats.push_back (p);
    for (auto& pat : pats)
    {
        std::map<int, juce::StringArray> has;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (const auto p = partIn (c, pat); ! isVocal (c) && ! p.empty())
                    has[roleOf (c, p)].add (idOf (c));
        for (auto& [role, ids] : has)
            if (out.count (role) == 0)
            {
                Source s { pat, {}, std::max (16, static_cast<int> (js::toNumber (js::get (pat, "len")))) };
                for (auto& [other, x] : has)
                    if (other != role)
                        s.clear.addArray (x);
                out[role] = s;
            }
    }
    return out;
}
double songEnd (const juce::var& S) // bars with clips
{
    double end = 0;
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            end = std::max (end, js::toNumber (js::get (k, "s")) + model::clipLen (S, k));
    return std::ceil (end / 16);
}
const char* roleName (int r) { return r == drums ? "drums" : r == bass ? "bass" : r == chords ? "chords" : "melody"; }

struct Section
{
    const wchar_t* re;
    const char* name;
    std::vector<int> roles;
    int bars;
};
const std::vector<Section>& sections()
{
    static const std::vector<Section> s {
        { L"\\bintros?\\b", "intro", { chords, lead }, 4 },
        { L"\\boutros?\\b", "outro", { chords, bass }, 4 },
        { L"\\bbreak ?downs?\\b|\\ba break\\b|\\bbreak section\\b", "breakdown", { chords, lead }, 4 },
        { L"\\bbridges?\\b", "bridge", { bass, chords }, 8 },
        { L"\\bpre.?chorus(es)?\\b", "pre-chorus", { drums, chords }, 4 },
        { L"\\bverses?\\b", "verse", { drums, bass, chords }, 8 },
        { L"\\bchorus(es)?\\b", "chorus", { drums, bass, chords, lead }, 8 },
        { L"\\b(an?|the|another|beat) drops?\\b", "drop", { drums, bass, chords, lead }, 8 },
    };
    return s;
}
} // namespace

bool songCommand (const String& t, Context& cx, Reply& r, const Writer& w)
{
    const auto& S = cx.S;
    const bool it = cx.last.empty(); // "it" is the song
    // --- "bring the drums in after 4 bars"
    if (const auto after = match (t, L"\\bafter (\\d+) bars?\\b"); ! after.isEmpty() && has (t, L"^(bring|start|add|put|have|let|drop)\\b"))
        return songCommand (replaced (t, L"\\bafter \\d+ bars?\\b", L" ").trim() + " at bar " + String (after[1].getIntValue() + 1), cx, r, w);
    // --- the pattern again, without some of it
    if (const auto m = match (t, L"\\b(?:copy|duplicate|clone|version|variation|take|(?:second|another|new|2nd|same) (?:pattern|loop))\\b.*\\b(?:without|with no|minus|no)\\b (.*)$"); ! m.isEmpty() && has (t, L"\\b(pattern|version|variation|loop|beat|it|this)\\b"))
        if (const auto tg = targetsIn (m[1], S); ! tg.list.empty())
        {
            r.act ({ { "do", "copyPattern" }, { "name", (js::get (model::curPat (S), "name").toString() + " without " + tg.names().replace ("the ", "")).substring (0, 40) } });
            for (auto& c : tg.list)
                r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
            r.act ({ { "do", "open" }, { "window", "rack" } });
            r.say.add ("You're on a copy of the pattern without " + tg.names() + ". The first one is as it was.");
            return true;
        }
    // --- empty all but some of the pattern
    if (has (t, L"^(clear|remove|delete|strip|take (out|away)|empty|get rid of|keep only|only keep|just keep)\\b"))
    {
        auto tg = targetsIn (t, S);
        const bool keep = has (t, L"\\b(keep)\\b");
        if (keep && ! tg.list.empty() && ! tg.all)
        {
            const auto names = tg.names();
            tg = targetsIn ("everything except " + t.fromFirstOccurrenceOf ("keep", false, true), S);
            tg.but = names;
        }
        if (tg.all && tg.but.isNotEmpty())
        {
            for (auto& c : tg.list)
                if (! isVocal (c))
                    r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
            r.act ({ { "do", "open" }, { "window", "rack" } });
            r.say.add ("Only " + tg.but + (tg.but.contains ("drums") || tg.but.contains (" and ") ? " are" : " is") + " left in this pattern. The other channels are still in the rack, just empty here.");
            return true;
        }
    }

    // --- songs: arranging, sections, length
    std::map<int, String> made; // the pattern to place for each part
    const auto src = sources (S);
    const auto ready = [&] (int role)
    {
        if (made.count (role) != 0)
            return;
        const auto& s = src.at (role);
        if (s.clear.isEmpty())
        {
            made[role] = js::get (s.pat, "id").toString();
            return;
        }
        const auto name = (js::get (s.pat, "name").toString() + " " + roleName (role)).substring (0, 40);
        // (made by an earlier request)
        if (const auto p = model::findPat (S, name); js::truthy (p) && js::get (p, "name").toString() == name)
        {
            made[role] = js::get (p, "id").toString();
            return;
        }
        r.act ({ { "do", "copyPattern" }, { "pattern", js::get (s.pat, "id") }, { "name", name } });
        for (auto& id : s.clear)
            r.act ({ { "do", "clear" }, { "channel", id }, { "pattern", name } });
        made[role] = name;
    };
    const auto lay = [&] (std::vector<int> roles, int bar, int bars)
    {
        std::erase_if (roles, [&src] (int x) { return src.count (x) == 0; });
        if (roles.empty())
            roles.push_back (src.begin()->first);
        for (int role : roles)
        {
            ready (role);
            r.act ({ { "do", "place" }, { "pattern", made[role] }, { "track", role + 1 }, { "bar", bar }, { "repeat", std::max (1, bars * 16 / src.at (role).len) } });
        }
    };
    const auto back = [&] // the pattern that was open, and the playlist in front
    {
        r.act ({ { "do", "selectPattern" }, { "pattern", js::get (model::curPat (S), "id") } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
    };
    const auto nothing = [&]
    {
        r.say.add ("There's nothing to arrange yet. Say \"make a house beat with chords and a bass line\" first, or \"make a song\" for a whole one.");
        return true;
    };
    const int end = static_cast<int> (songEnd (S)); // (the parts before this one are in it)
    if (has (t, L"^arrange\\b|\\b(turn|make|build|structure|lay|convert|put|finish|expand|stretch|develop|extend)\\b.*\\b(it|this|that|these|the (beat|loop|patterns?|idea)|my (beat|loop|patterns?|idea)|everything)\\b.*\\b(into|as|to|like|in) (an? )?(full |whole |complete |real |proper |finished )*(song|track|arrangement|structure)\\b|\\bstructure (it|this|my|the)\\b|^finish (the|this|my) (song|beat|track)$|\\b(song|arrange).* (from|with|out of|using) (this|these|my|the) (patterns?|loops?|beat|parts?)\\b")
        && ! has (t, L"\\b(put|add) (it|this|this pattern|that) (in|into|to|on) the\\b"))
    {
        if (src.empty())
            return nothing();
        const int at = end + 1;
        lay ({ chords, lead }, at, 4);
        lay ({ drums, bass, chords }, at + 4, 8);
        lay ({ drums, bass, chords, lead }, at + 12, 8);
        lay ({ chords, lead }, at + 20, 4);
        lay ({ drums, bass, chords, lead }, at + 24, 8);
        lay ({ chords, bass }, at + 32, 4);
        back();
        r.say.add ("Arranged what you have into a song of 36 bars" + (end > 0 ? ", after what was in the playlist, from bar " + String (at) : String()) + ": an intro (4), a verse (8), a chorus with everything (8), a break without drums (4), the chorus again (8) and an outro (4). "
                   "Press Space to hear it. Drums, bass, chords and melody are patterns on tracks of their own, so you can move and delete their blocks.");
        return true;
    }
    if (has (t, L"^(add|make|create|write|give|put|need|want|i need|i want|insert|throw|build|an?|another|include|do|start (it |the song )?with)\\b") && ! has (t, L"\\b(beat|melody|chords|bass ?line|sub drop|fill|vocals?)\\b.*\\b(intro|verse|chorus|drop)\\b"))
    {
        if (has (t, L"\\bbuild.?ups?\\b|\\bbuild (it )?up to\\b|\\btension\\b"))
        {
            if (src.empty())
                return nothing();
            const int at = end + 1;
            const auto snare = targetsIn ("snare", S), clap = targetsIn ("clap", S);
            const auto ch = ! snare.list.empty() ? idOf (snare.list.front()) : ! clap.list.empty() ? idOf (clap.list.front()) : String ("snare");
            r.act ({ { "do", "newPattern" }, { "name", "Build-up" }, { "length", 64 } });
            r.act ({ { "do", "steps" }, { "channel", ch }, { "steps", "4---4---4---4---5---5---5---5---6-6-6-6-6-6-6-6-778878887899899x" } });
            r.act ({ { "do", "place" }, { "track", 1 }, { "bar", at }, { "repeat", 1 } });
            if (src.count (chords) != 0 || src.count (lead) != 0)
                lay ({ src.count (chords) != 0 ? chords : lead }, at, 4);
            back();
            r.say.add ("Added a 4-bar build-up from bar " + String (at) + ": a roll that gets faster and louder over the " + (src.count (chords) != 0 ? "chords" : "melody") + ". Say \"add a drop\" to put the full beat after it.");
            return true;
        }
        const auto thing = replaced (t, L"\\b(before|after|in|during|for|at|into|under|over|on|to|until|towards) (the|each|every|my|a) (\\w+ )?(intro|outro|verse|chorus|bridge|drop|break ?down|pre.?chorus)(e?s)?\\b", L" ");
        const bool other = has (t, L"\\b(patterns?|called|named|channel)\\b|^make (the|my|this|that|it)\\b");
        for (auto& s : sections())
            if (! other && has (thing, s.re))
            {
                if (src.empty())
                    return nothing();
                const auto asked = match (t, L"\\b(\\d+)[ -]?bars?\\b");
                const int bars = asked.isEmpty() ? s.bars : std::clamp (asked[1].getIntValue(), 1, 64);
                auto roles = s.roles;
                const auto want = targetsIn (replaced (match (t + " ", L"\\bwith (.*)$").joinIntoString (" "), L"\\b(the|everything) (song|beat)\\b", L" "), S);
                if (! want.list.empty() && ! want.all)
                {
                    std::set<int> named;
                    for (auto& c : want.list)
                        named.insert (roleOf (c, partOf (c, S)));
                    roles.assign (named.begin(), named.end());
                }
                const bool front = String (s.name) == "intro" && end > 0;
                if (front)
                    r.act ({ { "do", "shiftSong" }, { "bars", bars } });
                const int at = front ? 1 : end + 1;
                lay (roles, at, bars);
                back();
                juce::StringArray with;
                for (int role : roles)
                    if (src.count (role) != 0)
                        with.add (roleName (role));
                r.say.add ("Added " + String (String (s.name).startsWithChar ('i') || String (s.name).startsWithChar ('o') ? "an " : "a ") + s.name + " of " + String (bars) + (bars > 1 ? " bars " : " bar ") + (front ? String ("at the start, and moved the rest back") : "from bar " + String (at)) + " ("
                           + (with.isEmpty() ? String (roleName (src.begin()->first)) : with.joinIntoString (", ")) + ").");
                return true;
            }
    }
    if (const auto mins = match (t, L"\\b(\\d+(?:\\.\\d+)?|half an?|one|an?(?= min)) ?-?(minutes?|mins?|seconds|secs)\\b"); (! mins.isEmpty() && has (t, L"\\b(long|song|track|make|last|longer|extend)\\b"))
        || (has (t, L"\\b(longer|extend|double|loop out|repeat)\\b") && has (t, L"\\b(song|track|arrangement|playlist|whole thing)\\b")))
    {
        if (end < 1)
            return src.empty() ? nothing() : (r.say.add ("The playlist is empty. Say \"arrange it into a song\" and I'll lay out what you have."), true);
        double bars = end * 2;
        if (! mins.isEmpty())
        {
            const double n = mins[1].startsWith ("half") ? .5 : std::max (1.0, mins[1].getDoubleValue());
            bars = std::ceil (n * (mins[2].startsWith ("s") ? 1 : 60) / (16 * model::stepSec (S)) / 4) * 4;
        }
        bars = std::min (bars, 400.0);
        if (bars <= end)
        {
            r.say.add ("The song is " + String (end) + " bars, which is that long already.");
            return true;
        }
        r.act ({ { "do", "repeatSong" }, { "bars", bars } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        r.say.add ("The song is " + String (bars, 0) + " bars long now: what was in the playlist repeats. To keep it interesting, take something out here and there, or say \"add a breakdown\".");
        return true;
    }
    // --- some of the pattern into the song: "put the drums in the playlist from bar 5 to 12"
    if (const auto m = match (t, L"\\b(?:at|from|on|in|to) bars? (\\d+)(?:\\s*(?:to|-|until|till|through|and)\\s*(?:bar )?(\\d+))?"); ! m.isEmpty() && has (t, L"^(put|place|add|start|bring|drop|have|play|use|let|make)\\b"))
        if (const auto tg = targetsIn (replaced (t, L"\\b(song|playlist|track|pattern|this|it)\\b", L" "), S); ! tg.list.empty() && ! tg.all && ! has (t, L"\\bpattern\\b"))
        {
            const auto p = partOf (tg.list.front(), S);
            if (p.empty())
                return false;
            const auto forBars = match (t, L"\\bfor (\\d+) bars?\\b");
            const int from = std::max (1, m[1].getIntValue()), bars = ! forBars.isEmpty() ? forBars[1].getIntValue() : m[2].isNotEmpty() ? std::max (1, m[2].getIntValue() - from + 1) : std::max (4, end - from + 1);
            juce::StringArray others;
            if (const auto* chans = js::get (S, "channels").getArray())
                for (auto& c : *chans)
                    if (std::none_of (tg.list.begin(), tg.list.end(), [&c] (auto& x) { return idOf (x) == idOf (c); }) && ! partIn (c, p.pat).empty())
                        others.add (idOf (c));
            auto id = js::get (p.pat, "id").toString();
            if (! others.isEmpty())
            {
                const auto name = (p.patName() + " " + tg.names().replace ("the ", "")).substring (0, 40);
                r.act ({ { "do", "copyPattern" }, { "pattern", id }, { "name", name } });
                for (auto& o : others)
                    r.act ({ { "do", "clear" }, { "channel", o }, { "pattern", name } });
                id = name;
            }
            // a track that is free there
            std::set<int> used;
            if (const auto* clips = js::get (S, "clips").getArray())
                for (auto& k : *clips)
                    if (const double s = js::toNumber (js::get (k, "s")); s < (from - 1 + bars) * 16 && s + model::clipLen (S, k) > (from - 1) * 16)
                        used.insert (static_cast<int> (js::toNumber (js::get (k, "t"))));
            int track = 0;
            while (used.count (track) != 0)
                ++track;
            r.act ({ { "do", "place" }, { "pattern", id }, { "track", track + 1 }, { "bar", from }, { "repeat", std::max (1, bars * 16 / p.len) } });
            back();
            r.say.add (tg.names().substring (0, 1).toUpperCase() + tg.names().substring (1) + (tg.list.size() > 1 ? " are" : " is") + " in the playlist from bar " + String (from) + " to " + String (from + bars - 1) + ".");
            return true;
        }

    // --- one drum of a style: "add trap hats"
    if (has (t, L"^(add|use|put|give|make|i want|try|change|get)\\b") && ! has (t, L"\\b(floor|every|beats?|drums|grooves?|patterns?|kit|loops?|sounds?|songs?|track|with|for)\\b"))
        if (const auto tg = targetsIn (t, S); tg.missing.isNotEmpty() ? tg.list.empty() : tg.list.size() == 1 && isDrum (tg.list.front()))
            if (const auto g = w.groove (t))
            {
                const auto cat = tg.list.empty() ? tg.missing : catOf (tg.list.front());
                const int len = std::max (16, static_cast<int> (js::toNumber (js::get (model::curPat (S), "len"))));
                for (auto& [sound, st] : g->parts)
                {
                    const auto* s = model::SoundCatalog::builtIn().find (sound);
                    if (sound != cat && (s == nullptr || s->cat != cat))
                        continue;
                    r.act ({ { "do", "steps" }, { "channel", tg.list.empty() ? tg.missing : idOf (tg.list.front()) }, { "steps", String::repeatedString (st, (len + 15) / 16).substring (0, len) } });
                    r.act ({ { "do", "open" }, { "window", "rack" } });
                    cx.about (tg);
                    r.say.add ("The " + (tg.list.empty() ? soundNameOf (tg.missing) : nameOf (tg.list.front())) + " plays a " + g->tag + " rhythm in this pattern now. " + g->tag.substring (0, 1).toUpperCase() + g->tag.substring (1) + " usually sits around " + String (g->bpm) + " BPM.");
                    return true;
                }
            }
    // --- the whole song's mood or style: "make it sadder", "turn it into drill"
    const bool song = has (t, L"^(make|turn|change|convert|switch|flip|give|get|i want|want|can it|have|let|it should|this should|it needs|needs?|more|less|less so|go|do)\\b") && has (t, L"\\b(it|this|that|song|track|beat|vibe|mood|feel(ing)?|thing|everything|atmosphere|more)\\b") && ! has (t, L"^(make|give|do|get|want|i want|have)( me)? (an?|some|new|another)\\b(?! .*\\b(vibe|mood|feel(ing)?|atmosphere)\\b)");
    const auto named = targetsIn (replaced (t, L"\\b(the|this|my|a|whole|entire)? ?(beat|song|track|thing|everything)\\b", L" "), S);
    if ((! song && ! named.drums) || ! it || (! named.list.empty() && ! (named.drums && has (t, L"^(make|turn|change|convert|switch|give)\\b"))))
        return false;
    static constexpr auto sadRe = L"\\b(sad(der)?|melanchol(y|ic)|emotional|depress(ing|ed)|heart.?br(eak|oken)|lonely|tragic|gloomy|blue|nostalgic|moody|moodier|cry)\\b";
    static constexpr auto darkRe = L"\\b(dark(er)?|evil|scar(y|ier)|creep(y|ier)|horror|spooky|spookier|sinister|menacing|haunt(ed|ing)|eerie|villain|ominous|halloween|nightmare|mysterious|minor)\\b";
    static constexpr auto happyRe = L"\\b(happ(y|ier)|cheerful|upbeat|bright(er)?|uplifting|joy(ful)?|summer|sunny|fun|positive|cute|wholesome|hopeful|major)\\b";
    static constexpr auto dreamRe = L"\\b(dream(y|ier)|ethereal|float(y|ing|ier)|spac(ey|ier|ious)|atmospheric|heavenly|haz(y|ier)|psychedelic|tripp(y|ier)|underwater|cinematic)\\b";
    static constexpr auto chillRe = L"\\b(chill(er|ed)?|relax(ed|ing)?|calm(er)?|mellow(er)?|smooth(er)?|peaceful|sleepy|cozy|laid.?back|softer|gentler|less (aggressive|intense|hype|hard))\\b";
    if (has (t, L"\\b(old|vintage|retro|nostalgic|dusty|like (a )?(vinyl|tape|cassette|record)|radio)\\b") && ! has (t, L"\\b(old|other) (one|version|beat)\\b"))
    {
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (! isVocal (c) && js::get (c, "type").toString() != "audio")
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "tone", std::clamp (cx.value (c, "tone", .6) - .15, 0.0, 1.0) }, { "drive", std::clamp (cx.value (c, "drv", 0) + .1, 0.0, 1.0) } });
        r.say.add ("For an older sound I took some brightness off every channel and added a little drive, like tape. Say \"undo\" if it isn't what you meant, or \"add vinyl crackle\".");
        return true;
    }
    const bool sad = has (t, sadRe), dark = has (t, darkRe), happy = has (t, happyRe), dream = has (t, dreamRe), chill = has (t, chillRe);
    // (a tone word right after talking about a channel is about that channel)
    const bool toneOnly = has (t, L"\\b(dark(er)?|bright(er)?|mellow(er)?|soft(er)?|smooth(er)?)\\b") && ! cx.earlier.empty() && has (t, L"\\bit\\b") && ! has (t, L"\\b(vibe|mood|feel)\\b");
    auto style = replaced (replaced (replaced (replaced (replaced (t, sadRe, L" "), darkRe, L" "), happyRe, L" "), dreamRe, L" "), chillRe, L" ");
    if (const auto g = w.groove (replaced (style, L"\\b(rage|epic|party|dance|dub|soundtrack|film|study)\\b", L" ")))
    {
        const auto kit = targetsIn ("drums", S);
        const auto p = model::curPat (S);
        const int len = std::max (16, static_cast<int> (js::toNumber (js::get (p, "len"))));
        std::set<String> played;
        for (auto& [sound, st] : g->parts)
        {
            const auto in = targetsIn (sound == "openhat" ? String ("open hat") : sound, S);
            const auto id = in.list.empty() ? sound : idOf (in.list.front());
            played.insert (id);
            r.act ({ { "do", "steps" }, { "channel", id }, { "steps", String::repeatedString (st, (len + 15) / 16).substring (0, len) } });
        }
        for (auto& c : kit.list)
            if (played.count (idOf (c)) == 0 && ! partIn (c, p).empty())
                r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
        r.act ({ { "do", "tempo" }, { "bpm", g->bpm } });
        r.act ({ { "do", "swing" }, { "amount", g->swing } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("This pattern has " + g->tag + " drums now, at " + String (g->bpm) + " BPM. Your melodies, chords and bass are the same. Say \"undo\" to get the old drums back.");
        return true;
    }
    if (named.drums || toneOnly || ! (sad || dark || happy || dream || chill) || has (t, L"\\b(louder|quieter)\\b"))
        return false;
    juce::StringArray did;
    const auto k = songKey (S);
    const bool isMajor = k.scale == "major" || k.scale == "mixolydian" || k.scale == "major pentatonic";
    const auto mood = [&] (const char* to)
    {
        // the same steps of the other scale
        const Scale from (k), into (Key { k.root, to, true });
        if (from.steps.size() != into.steps.size())
            return;
        int n = 0;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (! isDrum (c) && ! isVocal (c))
                    if (const auto* pats = js::get (S, "patterns").getArray())
                        for (auto& x : *pats)
                        {
                            auto p = partIn (c, x);
                            bool any = false;
                            for (auto& note : p.notes)
                                if (from.has (note.p))
                                    if (const double to2 = into.pitch (from.degree (note.p)); to2 != note.p)
                                    {
                                        note.p = to2;
                                        any = true;
                                        ++n;
                                    }
                            if (any)
                                write (p, r);
                        }
        r.act ({ { "do", "selectPattern" }, { "pattern", js::get (model::curPat (S), "id") } });
        r.act ({ { "do", "scale" }, { "key", model::noteNames()[static_cast<size_t> (k.root)] }, { "scale", to } });
        did.add ("moved the notes from " + String (isMajor ? "major to minor" : "minor to major") + (n > 0 ? " (" + String (n) + " of them)" : String()));
    };
    const auto faster = [&] (double by)
    {
        const double was = js::toNumber (js::get (S, "bpm")), to = std::clamp (std::round (was * by), 60.0, 200.0);
        if (juce::exactlyEqual (was, to))
            return;
        r.act ({ { "do", "tempo" }, { "bpm", to } });
        did.add (String (by < 1 ? "slowed it down to " : "sped it up to ") + String (to) + " BPM");
    };
    const auto turn = [&] (bool drumsToo, const char* act, const char* key, double dflt, double by, const String& say)
    {
        int n = 0;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (! isVocal (c) && js::get (c, "type").toString() != "audio" && (drumsToo ? isDrum (c) : ! isDrum (c) && ! isBass (c)))
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { act, std::clamp (cx.value (c, key, dflt) + by * amountOf (t), 0.0, 1.0) } });
                    ++n;
                }
        if (n > 0)
            did.add (say);
    };
    if (happy && ! (sad || dark))
    {
        if (! isMajor && k.known)
            mood ("major");
        faster (1.05);
        turn (false, "tone", "tone", .6, .1, "brightened the melodic sounds");
    }
    else if (sad || dark)
    {
        if (isMajor && k.known)
            mood ("minor");
        faster (sad ? .92 : .95);
        turn (false, "tone", "tone", .6, dark ? -.18 : -.1, "made the melodic sounds darker");
        turn (false, "reverb", "rev", 0, .12, "put them in a bigger room");
    }
    else if (dream)
    {
        turn (false, "reverb", "rev", 0, .22, "added reverb to the melodic sounds");
        turn (false, "delay", "dly", 0, .12, "a little echo");
        turn (false, "width", "wid", 0, .25, "made them wider");
    }
    else
    {
        faster (.92);
        turn (true, "vol", "vol", .8, -.08, "turned the drums down a little");
        turn (false, "tone", "tone", .6, -.1, "softened the melodic sounds");
    }
    const auto what = did.joinIntoString (", ");
    r.say.add ("For " + String (happy && ! sad && ! dark ? "a happier" : dark ? "a darker" : sad ? "a sadder" : dream ? "a dreamier" : "a calmer") + " feel I " + what + ". Say \"undo\" if it isn't what you meant" + (sad || dark ? ", or \"write a sad melody\" for notes to match." : "."));
    return true;
}

// ---------------------------------------------------------------------------
std::optional<LocalReply> noteRequest (const String& t, const juce::var& S)
{
    // --- each note in pieces
    static constexpr auto pieces = L"(\\d+(?:th|ths|nd|nds)?|half|halves|two|three|four|six|eight|sixteen|quarters|eighths|sixteenths)(?: (?:notes?|parts?|pieces?|bits?|hits?|equal parts))?";
    if (const auto m = match (t, (std::wstring (L"^(?:please |can you |could you |now )?(split|chop|slice|divide|break|subdivide|cut)\\b(?: up)? (.*?)(?: up)? (?:in ?to|in) ") + pieces + L"\\b\\W*$").c_str());
        ! m.isEmpty() && ! has (t, L"\\b(samples?|slices|tracks?|channels?|patterns?|clips?|stems?|songs?|audio|recording|vocals?|screen|window)\\b") && (m[1] != "cut" || has (t, L"\\b(notes?|each|every)\\b")))
    {
        auto tg = targetsIn (m[2], S);
        if (tg.list.empty() && has (m[2], L"\\b(it|them|that|this|notes?)\\b"))
            if (const auto c = model::findCh (S, js::get (S, "sel")); js::truthy (c))
                tg.list.push_back (c);
        if (tg.list.empty() || tg.all)
            return std::nullopt;
        static const std::map<String, int> words { { "half", 2 }, { "halves", 2 }, { "two", 2 }, { "three", 3 }, { "four", 4 }, { "six", 6 }, { "eight", 8 }, { "sixteen", 16 } };
        static const std::map<String, double> lengths { { "quarters", 4 }, { "eighths", 2 }, { "sixteenths", 1 }, { "4ths", 4 }, { "8ths", 2 }, { "8th", 2 }, { "16ths", 1 }, { "16th", 1 }, { "32nds", .5 }, { "32nd", .5 } };
        const auto len = lengths.find (m[3]);
        const auto word = words.find (m[3]);
        const int n = word != words.end() ? word->second : std::clamp (m[3].getIntValue(), 2, 16);
        Reply r;
        juce::StringArray did;
        for (auto& c : tg.list)
        {
            auto p = partOf (c, S);
            if (! p.roll || isVocal (c))
                continue;
            std::vector<Note> cut;
            for (auto& x : p.notes)
            {
                const int k = std::clamp (len != lengths.end() ? juce::roundToInt (x.l / len->second) : n, 1, std::max (1, static_cast<int> (x.l / .25)));
                for (int i = 0; i < k; ++i)
                {
                    auto y = x;
                    y.l = x.l / k;
                    y.s = x.s + i * y.l;
                    y.v = x.v * (i == 0 ? 1.0 : i % 2 == 0 ? .92 : .8);
                    cut.push_back (y);
                }
            }
            if (cut.size() == p.notes.size())
                continue;
            p.notes = cut;
            write (p, r);
            show (p, r);
            did.add (nameOf (c));
        }
        if (did.isEmpty())
            return LocalReply { "There are no notes long enough to split in " + tg.names() + ". This works on notes in the piano roll; for drums, try \"add a roll to the hats\".", {} };
        return LocalReply { "Split each note of the " + did.joinIntoString (" and the ") + (len != lengths.end() ? String (" into shorter ones") : " into " + String (n)) + ", so it repeats in a rhythm. Say \"undo\" to have the long notes back.", r.acts };
    }

    // --- another sound with the same chords or notes
    if (const auto m = match (t, L"^(?:please |can you |could you |now )?(?:add|make|create|write|give me|i want|i need|put(?: in)?)(?: me)? (?:an?|some|another) (.*?) (?:(?:that|which|to) )?(?:plays?|playing|follows?|following|doing|with|on)(?: along)?(?: to| with)? (?:the |my )?same (chords?|chord progression|progression|notes?|melody|tune|thing)\\b(.*)$"); ! m.isEmpty())
    {
        const bool chords = m[2].startsWith ("chord") || m[2] == "progression";
        juce::var from;
        size_t most = 0;
        if (const auto named = targetsIn (m[3], S); ! named.all)
            for (auto& c : named.list)
                if (const auto p = partOf (c, S); p.roll && (! chords || isChordal (p)) && p.notes.size() > most)
                {
                    from = c;
                    most = p.notes.size();
                }
        if (! js::truthy (from))
            if (const auto c = model::findCh (S, js::get (S, "sel")); js::truthy (c) && partOf (c, S).roll && (! chords || isChordal (partOf (c, S))))
                from = c;
        if (! js::truthy (from))
            if (const auto* chans = js::get (S, "channels").getArray())
                for (auto& c : *chans)
                    if (const auto p = partIn (c, model::curPat (S)); p.roll && ! isVocal (c) && isChordal (p) == chords && p.notes.size() > most)
                    {
                        from = c;
                        most = p.notes.size();
                    }
        if (! js::truthy (from))
            return std::nullopt;
        static constexpr auto moving = L"\\b(rh?yth?mic(al)?|choppy|chopped|stabby|stabs?|puls(e|ing)|bouncy|staccato|plucky|gated|off.?beat|syncopated)\\b";
        const bool rhythm = has (m[1], moving);
        const auto what = replaced (replaced (m[1], moving, L" "), L"\\b(synths?|sounds?|instruments?|parts?|new|other|different|nice|cool|little)\\b", L" ").trim();
        auto sound = what.isEmpty() ? String() : model::findSound (what);
        if (sound.isEmpty())
            sound = model::findSound (has (m[1], L"\\bsynth") || rhythm ? "Synth Pluck" : "Pad");
        Reply r;
        r.act ({ { "do", "layer" }, { "channel", idOf (from) }, { "sound", sound }, { "rhythm", rhythm }, { "part", true } });
        r.act ({ { "do", "open" }, { "window", "roll" } });
        const auto* s = model::SoundCatalog::builtIn().find (sound);
        return LocalReply { "Added **" + (s != nullptr ? s->name : sound) + "** with the same " + String (chords ? "chords" : "notes") + " as the " + nameOf (from) + (rhythm ? ", played in a syncopated rhythm" : "") + ". Say \"change the sound\" for another one, or \"undo\".", r.acts };
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
std::optional<LocalReply> partAnswer (const String& t, const juce::var& S)
{
    if (has (t, L"^where('?s| is| are| did)\\b"))
        if (const auto tg = targetsIn (t, S); tg.list.size() == 1 && ! has (t, L"\\b(knob|button|find|sounds)\\b"))
        {
            juce::StringArray in;
            if (const auto* pats = js::get (S, "patterns").getArray())
                for (auto& p : *pats)
                    if (! partIn (tg.list.front(), p).empty())
                        in.add (js::get (p, "name").toString());
            const bool muted = js::truthy (js::get (tg.list.front(), "mute"));
            return LocalReply { "The " + nameOf (tg.list.front()) + " is in the channel rack (F6)" + (in.isEmpty() ? String (", but plays nothing yet") : " and plays in " + in.joinIntoString (", ")) + (muted ? ". It's muted: say \"unmute the " + nameOf (tg.list.front()).toLowerCase() + "\"." : "."), {} };
        }
    if (! has (t, L"^(what|which|tell me|show me|list|is|are|does|how many|how)\\b"))
        return std::nullopt;
    const auto say = [] (const String& s) { return std::optional<LocalReply> (LocalReply { s, {} }); };
    if (has (t, L"\\bhow (many bars|long|many steps)\\b.*\\b(pattern|loop)\\b"))
    {
        const double len = std::max (16.0, js::toNumber (js::get (model::curPat (S), "len")));
        return say (js::get (model::curPat (S), "name").toString() + " is " + String (std::ceil (len / 16), 0) + (len > 16 ? " bars" : " bar") + " long (" + String (len, 0) + " steps). Say \"make the pattern 2 bars\" to change it.");
    }
    if (const auto m = match (t, L"\\b(what|which)\\b.*\\b(loudest|quietest)\\b"); ! m.isEmpty())
    {
        juce::var top;
        double at = 0;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (const double v = js::toNumber (js::get (c, "vol")) * (m[2] == "loudest" ? 1 : -1); ! js::truthy (top) || v > at)
                {
                    top = c;
                    at = v;
                }
        if (js::truthy (top))
            return say ("The " + nameOf (top) + " is set " + m[2] + ", at " + String (juce::roundToInt (std::abs (at) * 100)) + "%. How loud it sounds also depends on the sound itself: the meters in the mixer (F9) show that.");
    }
    if (has (t, L"\\b(what('?s| is)|show me|list|tell me what'?s)\\b.*\\b(in|on) (this|the|my) (current )?(pattern|beat|loop)\\b"))
    {
        juce::StringArray in;
        const auto pat = model::curPat (S);
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (const auto p = partIn (c, pat); ! p.empty())
                    in.add (nameOf (c) + " (" + String (p.roll ? static_cast<int> (p.notes.size()) : static_cast<int> (std::count_if (p.steps.begin(), p.steps.end(), [] (double v) { return v > 0; }))) + (p.roll ? " notes)" : " hits)"));
        return say (in.isEmpty() ? "The pattern " + js::get (pat, "name").toString() + " is empty. Say \"make a house beat in this pattern\"." : js::get (pat, "name").toString() + " has " + in.joinIntoString (", ") + ".");
    }
    if (has (t, L"\\b(what|which|name|list) (are )?(the |these |those |my )?chords?\\b") && ! has (t, L"\\b(fit|go(es)? with|should|can|could|are in|use|work)\\b"))
        for (auto& pat : [&S] { std::vector<juce::var> v { model::curPat (S) }; if (const auto* a = js::get (S, "patterns").getArray()) v.insert (v.end(), a->begin(), a->end()); return v; }())
            if (const auto ch = chordsOf (S, pat); ! ch.empty())
            {
                juce::StringArray n;
                for (auto& h : ch)
                {
                    std::set<int> pcs;
                    if (const auto* chans = js::get (S, "channels").getArray())
                        for (auto& c : *chans)
                            if (const auto p = partIn (c, pat); ! isDrum (c) && ! isBass (c) && isChordal (p))
                                for (auto& x : p.notes)
                                    if (x.s == h.s)
                                        pcs.insert ((juce::roundToInt (x.p) - h.root + 12) % 12);
                    const auto in = [&pcs] (int i) { return pcs.count (i) != 0; };
                    n.add (model::noteNames()[static_cast<size_t> (h.root)] + (in (3) ? (in (6) && ! in (7) ? "dim" : "m") : in (4) ? (in (8) && ! in (7) ? "aug" : "") : in (5) ? "sus4" : in (2) ? "sus2" : "") + (in (10) ? "7" : in (11) ? "maj7" : ""));
                }
                return say ("The chords in " + js::get (pat, "name").toString() + " are **" + n.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 "))) + "**.");
            }
    const auto tg = targetsIn (replaced (t, L"\\bsounds?\\b", L" "), S);
    if (tg.list.empty() || tg.all || tg.list.size() > 3 || ! has (t, L"\\b(the|my)\\b"))
        return std::nullopt;
    const auto& c = tg.list.front();
    const auto p = partOf (c, S);
    if (has (t, L"\\b(notes?|chords?|play(ing|s)?|melody)\\b") && has (t, L"\\b(play(ing|s)?|in|does|has|are|is)\\b") && has (t, L"\\b(what|which|show|list|tell)\\b") && ! has (t, L"\\bsound|instrument\\b"))
    {
        if (p.empty())
            return say ("The " + nameOf (c) + " doesn't play anything yet. Say \"write a melody on the " + nameOf (c).toLowerCase() + "\".");
        juce::StringArray n;
        const auto name = [] (double x) { return model::noteNames()[static_cast<size_t> (juce::roundToInt (x) % 12)]; };
        if (! p.roll)
        {
            for (size_t i = 0; i < p.steps.size() && n.size() < 24; ++i)
                if (p.steps[i] > 0)
                    n.add (String (i + 1));
            return say ("The " + nameOf (c) + " hits on step" + (n.size() > 1 ? "s " : " ") + n.joinIntoString (", ") + " of " + p.patName() + ".");
        }
        std::map<double, juce::StringArray> at;
        for (auto& x : p.notes)
            at[x.s].addIfNotAlreadyThere (name (x.p));
        for (auto& [s, names] : at)
            if (n.size() < 24)
                n.add (names.joinIntoString ("+"));
        const auto k = songKey (S);
        return say ("In " + p.patName() + " the " + nameOf (c) + " plays " + n.joinIntoString (", ") + (at.size() > 24 ? " and more" : "") + ". The song is in " + model::noteNames()[static_cast<size_t> (k.root)] + " " + k.scale + ".");
    }
    if (has (t, L"\\b(sound|sample|instrument|preset)\\b") && has (t, L"\\b(is|does|am|using|on|like)\\b") && has (t, L"^(what|which|tell me)\\b"))
        return say ("The " + nameOf (c) + " plays " + soundNameOf (js::get (c, "type").toString()) + ", from " + catOf (c) + ". Say \"change the sound of the " + nameOf (c).toLowerCase() + "\" for another one, or \"what " + catOf (c).toLowerCase() + " do you have?\".");
    return std::nullopt;
}
} // namespace bb::assistant
