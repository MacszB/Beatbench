#include "graph/Graph.h"

#include "model/JsValue.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bb::graph
{
namespace
{
constexpr double none = std::numeric_limits<double>::quiet_NaN();
constexpr double twoPi = juce::MathConstants<double>::twoPi;

// a square's and a saw's corners, rounded so that they don't ring at notes they shouldn't
double corner (double p, double step)
{
    if (p < step)
    {
        const double k = p / step;
        return k + k - k * k - 1;
    }
    if (p > 1 - step)
    {
        const double k = (p - 1) / step;
        return k * k + k + k + 1;
    }
    return 0;
}
double sawAt (double p, double step) { return 2 * p - 1 - corner (p, step); }
double squareAt (double p, double step) { return (p < .5 ? 1 : -1) + corner (p, step) - corner (p < .5 ? p + .5 : p - .5, step); }
double turn (double p) { return p - std::floor (p); }
} // namespace

const std::vector<SoundInfo>& sounds()
{
    static const std::vector<SoundInfo> all { { "sine", "Sine", "Pure and round: kicks and deep bass" },
                                              { "triangle", "Triangle", "Soft, a little hollow" },
                                              { "square", "Square", "Buzzy, like an old game console" },
                                              { "saw", "Saw", "Bright and sharp: basses and leads" },
                                              { "organ", "Organ", "Warm: chords and stabs" },
                                              { "bell", "Bell", "Clear and metallic" },
                                              { "cowbell", "Cowbell", "The phonk one" },
                                              { "noise", "Noise", "Hats, claps and risers: the height is how bright it is" },
                                              { "wave", "Raw wave", "The curve is the sound itself, from -1 to 1. Use t, the time in seconds" } };
    return all;
}

void Sheet::removeLine (int i)
{
    if (i < 0 || i >= static_cast<int> (lines.size()))
        return;
    const auto gone = lines[static_cast<size_t> (i)].y.fromFirstOccurrenceOf ("y =", false, false).trim();
    const auto its = "(" + (gone.isNotEmpty() ? gone : lines[static_cast<size_t> (i)].y.trim()) + ")";
    lines.erase (lines.begin() + i);
    const auto renamed = [&] (const juce::String& s)
    {
        juce::String out;
        for (int k = 0; k < s.length(); ++k)
        {
            if (s[k] != 'y' && s[k] != 'Y')
            {
                out << juce::String::charToString (s[k]);
                continue;
            }
            int n = 0, e = k + 1;
            for (; e < s.length(); ++e)
            {
                const auto c = s[e];
                const int d = c >= '0' && c <= '9' ? static_cast<int> (c - '0') : c >= 0x2080 && c <= 0x2089 ? static_cast<int> (c - 0x2080) : -1;
                if (d < 0)
                    break;
                n = std::min (1000, n * 10 + d);
            }
            if (e == k + 1)
                out << "y";
            else if (n == i + 1)
                out << its;
            else
                out << "y" << (n > i + 1 ? n - 1 : n);
            k = e - 1;
        }
        return out;
    };
    for (size_t k = static_cast<size_t> (i); k < lines.size(); ++k)
    {
        lines[k].y = renamed (lines[k].y);
        lines[k].loud = renamed (lines[k].loud);
    }
}

juce::var Sheet::toVar() const
{
    juce::Array<juce::var> list, ks;
    for (auto& l : lines)
        list.add (js::obj ({ { "name", l.name }, { "y", l.y }, { "v", l.loud }, { "snd", juce::String (graph::sounds()[static_cast<size_t> (l.sound)].id) }, { "vol", l.volume }, { "grit", l.grit },
                             { "key", l.inKey }, { "on", l.on } }));
    for (const double k : sliders)
        ks.add (k);
    return js::obj ({ { "title", title }, { "bars", static_cast<double> (bars) }, { "bpm", madeFor }, { "k", ks }, { "lines", list } });
}

Sheet Sheet::from (const juce::var& v)
{
    const auto number = [] (const juce::var& o, const char* k, double lo, double hi, double normal)
    {
        const double x = js::toNumber (o, k);
        return std::isfinite (x) ? std::clamp (x, lo, hi) : normal;
    };
    Sheet s;
    s.title = js::get (v, "title").toString().substring (0, 60);
    const int b = juce::roundToInt (number (v, "bars", 1, 4, 2));
    s.bars = b == 3 ? 4 : b;
    s.madeFor = number (v, "bpm", 0, 240, 0);
    if (const auto* k = js::get (v, "k").getArray())
        for (int i = 0; i < std::min (4, k->size()); ++i)
            if (const double x = js::toNumber ((*k)[i]); std::isfinite (x))
                s.sliders[static_cast<size_t> (i)] = std::clamp (x, -12.0, 12.0);
    if (const auto* a = js::get (v, "lines").getArray())
        for (auto& o : *a)
        {
            if (! js::isObject (o) || s.lines.size() >= mostLines)
                continue;
            Line l;
            l.name = js::get (o, "name").toString().substring (0, 40);
            l.y = js::get (o, "y").toString().substring (0, 2000);
            l.loud = js::get (o, "v").toString().substring (0, 2000);
            const auto id = js::get (o, "snd").toString().toLowerCase();
            for (size_t i = 0; i < graph::sounds().size(); ++i)
                if (id == graph::sounds()[i].id)
                    l.sound = static_cast<Sound> (i);
            l.volume = number (o, "vol", 0, 1, .6);
            l.grit = number (o, "grit", 0, 1, 0);
            l.inKey = js::truthy (js::get (o, "key"));
            l.on = ! js::has (o, "on") || js::truthy (js::get (o, "on"));
            s.lines.push_back (l);
        }
    return s;
}

Score::Score (const Sheet& s, const Tune& t) : mine (s), song (t)
{
    for (int i = 0; i < static_cast<int> (mine.lines.size()); ++i)
    {
        const auto& l = mine.lines[static_cast<size_t> (i)];
        y.emplace_back (l.y, i);
        loud.emplace_back (l.loud, i);
        std::vector<int> all;
        for (const auto* f : { &y.back(), &loud.back() })
            for (const int k : f->usesLines())
            {
                for (const int m : needs[static_cast<size_t> (k)])
                    all.push_back (m);
                all.push_back (k);
            }
        std::sort (all.begin(), all.end());
        all.erase (std::unique (all.begin(), all.end()), all.end());
        needs.push_back (std::move (all));
    }
}

juce::String Score::problem (int line) const
{
    const auto i = static_cast<size_t> (line);
    if (y[i].problem().isNotEmpty())
        return y[i].problem();
    if (loud[i].problem().isNotEmpty())
        return "How loud: " + loud[i].problem();
    for (const int k : needs[i])
        if (y[static_cast<size_t> (k)].problem().isNotEmpty())
            return "It uses y" + juce::String (k + 1) + ", which can't be read yet";
    return {};
}

std::optional<std::pair<double, double>> Score::silentPart (int line) const
{
    if (loud[static_cast<size_t> (line)].empty() || problem (line).isNotEmpty())
        return {};
    constexpr int per = 32;
    const auto n = static_cast<size_t> (mine.beats()) * per;
    std::vector<double> x (n), h (n), v (n);
    for (size_t i = 0; i < n; ++i)
        x[i] = (static_cast<double> (i) + .5) / per;
    at (line, x.data(), static_cast<int> (n), h.data(), v.data());
    size_t best = 0, from = 0, now = 0;
    for (size_t i = 0; i < n; ++i)
    {
        now = ! std::isnan (h[i]) && v[i] <= 0 ? now + 1 : 0;
        if (now > best)
        {
            best = now;
            from = i + 1 - now;
        }
    }
    if (best < per)
        return {};
    return std::pair { static_cast<double> (from) / per, static_cast<double> (from + best) / per };
}

bool Score::usesSlider (int i) const
{
    return std::any_of (y.begin(), y.end(), [i] (auto& f) { return f.usesSlider (i); }) || std::any_of (loud.begin(), loud.end(), [i] (auto& f) { return f.usesSlider (i); });
}

void Score::at (int line, const double* x, int n, double* outY, double* outLoud) const
{
    const auto me = static_cast<size_t> (line);
    if (y[me].empty() || problem (line).isNotEmpty())
    {
        std::fill (outY, outY + n, none);
        std::fill (outLoud, outLoud + n, 0.0);
        return;
    }
    std::vector<std::vector<double>> below (me);
    for (const int k : needs[me])
        below[static_cast<size_t> (k)].resize (Formula::block);
    Formula::Inputs in;
    in.secondsPerBeat = 60 / song.bpm;
    in.sliders = mine.sliders;
    in.lines = &below;
    const auto& l = mine.lines[me];
    for (int from = 0; from < n; from += Formula::block)
    {
        const int count = std::min (Formula::block, n - from);
        in.x = x + from;
        for (const int k : needs[me])
            y[static_cast<size_t> (k)].run (in, count, below[static_cast<size_t> (k)].data());
        y[me].run (in, count, outY + from);
        if (loud[me].empty())
            std::fill (outLoud + from, outLoud + from + count, 1.0);
        else
            loud[me].run (in, count, outLoud + from);
    }
    for (int i = 0; i < n; ++i)
    {
        if (! std::isfinite (outY[i]) || std::isnan (outLoud[i]))
        {
            outY[i] = none;
            outLoud[i] = 0;
            continue;
        }
        outLoud[i] = std::clamp (outLoud[i], 0.0, 1.0);
        if (l.inKey && l.sound != Sound::noise && l.sound != Sound::wave)
        {
            // the nearest note of the key (the lower one when two are as near)
            const double want = std::clamp (outY[i], -200.0, 200.0);
            const int mid = static_cast<int> (std::floor (want + .5));
            for (int away = 0; away < 7; ++away)
            {
                const int down = mid - away, up = mid + away;
                const bool a = song.scale[static_cast<size_t> ((down % 12 + 12) % 12)], b = song.scale[static_cast<size_t> ((up % 12 + 12) % 12)];
                if (a || b)
                {
                    outY[i] = a && (! b || want - down <= up - want) ? down : up;
                    break;
                }
            }
        }
    }
}

std::vector<float> Score::render (int line, double sr, const std::function<bool()>& stop) const
{
    const auto total = static_cast<size_t> (std::llround (mine.beats() / (song.bpm / 60 / sr)));
    auto out = synth (line, total, sr, 0, [this, line] (const double* x, int n, double* h, double* v) { at (line, x, n, h, v); }, stop);
    // the end meets the start without a click
    const auto fade = std::min (out.size(), static_cast<size_t> (.003 * sr));
    for (size_t i = 0; i < fade; ++i)
        out[out.size() - 1 - i] *= static_cast<float> (i) / static_cast<float> (fade);
    return out;
}

std::vector<float> Score::synth (int line, size_t total, double sr, double waves, const Curve& curve, const std::function<bool()>& stop) const
{
    const auto& l = mine.lines[static_cast<size_t> (line)];
    const double perSample = song.bpm / 60 / sr;
    const double second = l.sound == Sound::bell ? 3.5 : waves > 0 ? std::round (1.483 * waves) / waves : 1.483; // (the second wave of a bell or a cowbell)
    std::vector<float> out (total, 0.0f);
    constexpr int size = 1024;
    std::array<double, size> x, h, v;
    const double up = 1 / (.0015 * sr), down = 1 / (.006 * sr), glideV = 1 - std::exp (-1 / (.0008 * sr));
    const double drive = 1 + 30 * l.grit * l.grit, even = 1 / std::tanh (drive);
    double gate = 0, level = 0, phase = 0, phase2 = 0, pitch = 440, held = 0, dc = 0, s1 = 0, s2 = 0;
    juce::Random dice (12345 + line);
    for (size_t from = 0; from < total; from += size)
    {
        if (stop && stop())
            return {};
        const int n = static_cast<int> (std::min<size_t> (size, total - from));
        for (int i = 0; i < n; ++i)
            x[static_cast<size_t> (i)] = static_cast<double> (from + static_cast<size_t> (i)) * perSample;
        curve (x.data(), n, h.data(), v.data());
        for (int i = 0; i < n; ++i)
        {
            const double y0 = h[static_cast<size_t> (i)];
            const bool sounding = ! std::isnan (y0);
            if (sounding)
            {
                if (gate <= 0)
                {
                    phase = phase2 = 0; // (every note starts the same way)
                    level = v[static_cast<size_t> (i)];
                }
                held = y0;
                pitch = 440 * std::exp2 ((song.root() + std::clamp (y0, -90.0, 110.0) - 69) / 12);
                level += (v[static_cast<size_t> (i)] - level) * glideV;
            }
            gate = sounding ? std::min (1.0, gate + up) : std::max (0.0, gate - down);
            if (gate <= 0)
                continue;
            double s = 0;
            const double hz = std::min (pitch, sr * .45), step = hz / sr;
            switch (l.sound)
            {
                case Sound::sine: s = .85 * std::sin (twoPi * phase); break;
                case Sound::triangle: s = .85 * (1 - 4 * std::abs (turn (phase + .25) - .5)); break;
                case Sound::square: s = .42 * squareAt (phase, step); break;
                case Sound::saw: s = .5 * sawAt (phase, step); break;
                case Sound::organ:
                {
                    double sum = 0;
                    static constexpr std::array<std::pair<double, double>, 5> pipes { { { 1, 1 }, { 2, .7 }, { 3, .45 }, { 4, .3 }, { 6, .15 } } };
                    for (auto& [times, amount] : pipes)
                        if (hz * times < sr * .45)
                            sum += amount * std::sin (twoPi * phase * times);
                    s = .36 * sum;
                    break;
                }
                case Sound::bell: s = .75 * std::sin (twoPi * phase + 1.4 * std::min (1.0, 2500 / hz) * std::sin (twoPi * phase2)); break;
                case Sound::cowbell: s = .3 * (squareAt (phase, step) + squareAt (phase2, std::min (.45, step * second))); break;
                case Sound::noise:
                {
                    // noise around three octaves above the note
                    const double g = std::tan (juce::MathConstants<double>::pi * std::min (.45, pitch * 8 / sr)), k = 1 / 1.1, a1 = 1 / (1 + g * (g + k));
                    const double in = dice.nextDouble() * 2 - 1, v3 = in - s2, v1 = a1 * s1 + a1 * g * v3, v2 = s2 + a1 * g * s1 + a1 * g * g * v3;
                    s1 = 2 * v1 - s1;
                    s2 = 2 * v2 - s2;
                    s = .9 * std::tanh (1.9 * v1 / std::sqrt (std::max (.03, std::min (1.0, 2 * g))));
                    break;
                }
                case Sound::wave:
                {
                    const double raw = std::clamp (sounding ? y0 : held, -1.0, 1.0);
                    dc += (raw - dc) * (twoPi * 12 / sr); // (a curve that stays up is silence, not a push on the speaker)
                    s = .8 * (raw - dc);
                    break;
                }
            }
            phase = turn (phase + step);
            phase2 = turn (phase2 + std::min (.45, step * second));
            if (l.grit > 0)
                s = .8 * std::tanh (drive * s * level) * even * (.25 + .75 * level); // (it breaks up as it gets louder, and still fades)
            else
                s *= level;
            out[from + static_cast<size_t> (i)] = static_cast<float> (s * gate);
        }
    }
    return out;
}

juce::String Score::signature (int line) const
{
    juce::String s;
    const auto part = [&] (int i, bool below)
    {
        const auto& l = mine.lines[static_cast<size_t> (i)];
        s << l.y << "|";
        if (! below)
            s << l.loud << "|" << static_cast<int> (l.sound) << "|" << l.grit << "|" << (l.inKey ? 1 : 0) << "|" << i;
        s << "\n";
    };
    for (const int k : needs[static_cast<size_t> (line)])
        part (k, true);
    part (line, false);
    for (int i = 0; i < 4; ++i)
        if (usesSlider (i))
            s << mine.sliders[static_cast<size_t> (i)] << ",";
    s << mine.bars << "," << song.bpm << "," << song.key;
    for (const bool b : song.scale)
        s << (b ? "1" : "0");
    return s;
}

std::vector<Score::Note> Score::notes (int line) const
{
    // quarter steps, each with the pitch it mostly has
    constexpr int per = 8;
    const int cells = static_cast<int> (mine.beats()) * 16;
    std::vector<double> x (static_cast<size_t> (cells * per)), h (x.size()), v (x.size());
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (static_cast<double> (i) + .5) / (16 * per);
    at (line, x.data(), static_cast<int> (x.size()), h.data(), v.data());
    std::vector<Note> out;
    bool open = false;
    double before = 0;
    for (int c = 0; c < cells; ++c)
    {
        std::vector<double> here;
        double top = 0;
        bool again = false; // it gets loud again: the same note is struck once more
        for (int i = 0; i < per; ++i)
        {
            const auto k = static_cast<size_t> (c * per + i);
            if (! std::isnan (h[k]) && v[k] > .02)
                here.push_back (h[k]);
            again = again || v[k] > before + .25;
            before = v[k];
            top = std::max (top, v[k]);
        }
        if (static_cast<int> (here.size()) * 2 < per)
        {
            open = false;
            continue;
        }
        std::nth_element (here.begin(), here.begin() + static_cast<std::ptrdiff_t> (here.size() / 2), here.end());
        const int p = std::clamp (juce::roundToInt (song.root() + std::clamp (here[here.size() / 2], -60.0, 90.0)), 12, 108);
        if (open && ! again && out.back().pitch == p)
        {
            out.back().length += .25;
            out.back().velocity = std::max (out.back().velocity, top);
        }
        else
            out.push_back ({ p, c * .25, .25, top });
        open = true;
    }
    for (auto& n : out)
        n.velocity = std::clamp (.25 + .7 * n.velocity, .1, 1.0);
    return out;
}

std::vector<float> mix (const std::vector<std::pair<const std::vector<float>*, double>>& parts)
{
    std::vector<float> out;
    for (auto& [p, volume] : parts)
    {
        if (p->size() > out.size())
            out.resize (p->size(), 0.0f);
        for (size_t i = 0; i < p->size(); ++i)
            out[i] += (*p)[i] * static_cast<float> (volume);
    }
    for (auto& s : out) // straight up to .7, then it bends and stays under 1
        if (const float a = std::abs (s); a > .7f)
            s = std::copysign (.7f + .3f * std::tanh ((a - .7f) / .3f), s);
    return out;
}

namespace
{
juce::String u (const char* text) { return juce::String (juce::CharPointer_UTF8 (text)); }
Line made (const char* name, const char* y, const char* loud, Sound s, double volume, double grit = 0, bool inKey = false)
{
    return { name, u (y), u (loud), s, volume, grit, inKey, true };
}
} // namespace

const std::vector<Sheet>& examples()
{
    static const std::vector<Sheet> all {
        { "Hardtekk", 2, 160, { 1, 1, 1, 1 },
          { made ("Melody", "12 + 7sin(π⌊2x⌋/3) · cos(π⌊2x⌋/4) {{2x} < 0.85}", "", Sound::square, .34, .25, true),
            made ("Kick", "42e^(-14{x}) - 14", "1 - {x}^3", Sound::sine, .55, .7),
            made ("Off-beat bass", "-12 + 5e^(-20{2x}) {{x} >= 0.5}", "1 - 0.6{2x}", Sound::saw, .5, .4),
            made ("Hats", "pick(4x, 34, 36, 40, 34)", "e^(-9{4x}) · pick(4x, 0.3, 0.3, 1, 0.4)", Sound::noise, .45),
            made ("Clap", "10 {mod(x, 2) >= 1}", "e^(-9{x})", Sound::noise, .6, .2),
            made ("Octave up", "y1 + 12 {x >= 4}", "1 - 0.7{2x}", Sound::triangle, .3),
            made ("Riser", "24 + 6(x - 6) + 0.8sin(60πx) {x >= 6}", "(x - 6)/2", Sound::saw, .4) } },
        { "Phonk", 2, 130, { 1, 1, 1, 1 },
          { made ("Cowbell", "pick(4x, 12, 12, 15, 12, 19, 12, 17, 15, 12, 12, 10, 12, 15, 17, 15, 10)", "e^(-2.5{4x})", Sound::cowbell, .55, .3, true),
            made ("808", "pick(x/2, -12, -12, -16, -14) + 18e^(-40{x/2})", "1 - 0.7{x/2}", Sound::sine, .5, .6),
            made ("Kick", "36e^(-5{4x}) - 14 {hit(mod(4x, 8), 0, 3, 6)}", "1 - {4x}^2", Sound::sine, .6, .4),
            made ("Snare", "8 {mod(x, 2) >= 1}", "e^(-7{x})", Sound::noise, .6, .3),
            made ("Hats", "36", "0.7e^(-6{4x · pick(x, 1, 1, 1, 2)})", Sound::noise, .35) } },
        { "House", 2, 124, { 1, 1, 1, 1 },
          { made ("Kick", "40e^(-16{x}) - 14", "e^(-2.5{x})", Sound::sine, .75, .25),
            made ("Off-beat hat", "36 {{x} >= 0.5}", "e^(-7({x} - 0.5))", Sound::noise, .4),
            made ("Clap", "10 {mod(x, 2) >= 1}", "e^(-10{x})", Sound::noise, .5),
            made ("Bass", "-12 + pick(x/4, 0, -4) {{x} >= 0.25}", "e^(-1.5{4x})", Sound::saw, .45, .15),
            made ("Chord", "12 + pick(x/4, 0, -4) {euclid(5, 16, 4x)}", "e^(-1.2{4x})", Sound::organ, .32),
            made ("Its third", "y5 + pick(x/4, 3, 4)", "e^(-1.2{4x})", Sound::organ, .3),
            made ("Its fifth", "y5 + 7", "e^(-1.2{4x})", Sound::organ, .3) } },
        { "Trap", 2, 140, { 1, 1, 1, 1 },
          { made ("808 with a slide", "{x < 7: pick(x/2, -12, -9, -16, -14), -14 + 12(x - 7)} + 14e^(-40{x/2})", "1 - 0.6{x/2}", Sound::sine, .5, .5),
            made ("Hat rolls", "36", "e^(-5{x · pick(x, 2, 2, 4, 2, 6, 2, 4, 8)}) · 0.8", Sound::noise, .4),
            made ("Snare", "9 {hit(mod(x, 4), 2)}", "e^(-6{x})", Sound::noise, .65, .2),
            made ("Kick", "36e^(-5{4x}) - 14 {hit(mod(4x, 16), 0, 7, 10)}", "1 - {4x}^2", Sound::sine, .7, .3),
            made ("Bells", "12 + pick(2x, 0, 3, 7, 3, 8, 7, 3, 2)", "e^(-2.2{2x})", Sound::bell, .35, 0, true) } },
        { "Game console", 2, 150, { 1, 1, 1, 1 },
          { made ("Fast chords", "12 + pick(x/2, 0, -4, 3, -2) + pick(8x, 0, pick(x/2, 3, 4, 4, 4), 7, 12)", "0.9", Sound::square, .26),
            made ("Bass", "pick(x/2, 0, -4, 3, -2) - 12 {{2x} < 0.7}", "", Sound::triangle, .7),
            made ("Tune", "24 + pick(2x, 0, 0, 3, 2, 0, -2, -5, -2, 0, 3, 7, 5, 3, 2, 0, -2) + 0.3sin(12πx) {{2x} < 0.9}", "", Sound::square, .26),
            made ("Kick", "30e^(-9{2x}) - 12 {hit(mod(2x, 4), 0, 3)}", "1 - {2x}", Sound::triangle, .8),
            made ("Snare", "14 {mod(x, 2) >= 1}", "e^(-9{x})", Sound::noise, .45) } },
        { "Slow waves", 4, 84, { 1, 1, 1, 1 },
          { made ("First wave", "12 + 7sin(πx/4)", "0.6 + 0.4cos(πx)", Sound::triangle, .4, 0, true),
            made ("Second wave", "19 + 5sin(πx/2 + 2)", "e^(-1.5{x})", Sound::bell, .35, 0, true),
            made ("Ground", "-12 + pick(x/4, 0, -4, 3, -2)", "min(1, 6{x/4}, 6 - 6{x/4})", Sound::organ, .45),
            made ("Sea", "16 + 14sin(πx/8)", "0.35 + 0.25sin(πx/8)", Sound::noise, .3) } } };
    return all;
}

bool outgrown (const Sheet& s)
{
    for (auto& e : examples())
        if (e.title == s.title)
            return ! std::all_of (e.lines.begin(), e.lines.end(), [&s] (auto& l) { return std::any_of (s.lines.begin(), s.lines.end(), [&l] (auto& m) { return m.y == l.y; }); });
    return false;
}

const std::vector<Line>& starters()
{
    static const std::vector<Line> all {
        made ("Melody", "12 + 7sin(πx/2) · cos(πx/3)", "e^(-1.5{2x})", Sound::square, .35, 0, true),
        made ("Kick", "40e^(-14{x}) - 14", "1 - {x}^2", Sound::sine, .85, .4),
        made ("Bass", "-12 + pick(x/4, 0, -4) {{x} >= 0.5}", "1 - 0.6{2x}", Sound::saw, .5, .2),
        made ("Hats", "36", "e^(-8{4x}) · pick(4x, 0.5, 0.3, 1, 0.3)", Sound::noise, .4),
        made ("Clap", "10 {mod(x, 2) >= 1}", "e^(-9{x})", Sound::noise, .55),
        made ("Arpeggio", "12 + pick(4x, 0, 3, 7, 12)", "e^(-2{4x})", Sound::bell, .35),
        made ("Riser", "6x + 0.8sin(40πx)", "x/8", Sound::saw, .22),
        made ("Raw wave", "sin(tau · 110t) · sin(tau · 111.5t)", "", Sound::wave, .4) };
    return all;
}
} // namespace bb::graph
