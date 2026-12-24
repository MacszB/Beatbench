#include "assistant/SongFeel.h"

#include "model/Lookup.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <regex>

namespace bb::assistant
{
namespace
{
using juce::String;
constexpr double rate = 22050; // everything is worked out at this rate
constexpr int hop = 220;       // the onsets' frames: about 10 ms
constexpr double frameRate = rate / hop;
constexpr double pi = 3.14159265358979323846;

using Curve = std::vector<float>;

float quantile (Curve v, double q)
{
    if (v.empty())
        return 0;
    const auto k = static_cast<size_t> (std::clamp (q, 0.0, 1.0) * static_cast<double> (v.size() - 1));
    std::nth_element (v.begin(), v.begin() + static_cast<std::ptrdiff_t> (k), v.end());
    return v[k];
}
double at (const Curve& c, double x) // between two frames
{
    if (c.empty() || x < 0 || x >= static_cast<double> (c.size() - 1))
        return 0;
    const auto i = static_cast<size_t> (x);
    const double f = x - static_cast<double> (i);
    return c[i] * (1 - f) + c[i + 1] * f;
}
double peakAt (const Curve& c, double x, double around) // the largest near a place
{
    double m = 0;
    for (double d = -around; d <= around + 1e-9; d += 1)
        m = std::max (m, at (c, x + d));
    return m;
}
// what sticks out of its surroundings, at the same scale for every band
void sharpen (Curve& c)
{
    const int w = static_cast<int> (frameRate * .4);
    std::vector<double> sum (c.size() + 1, 0.0);
    for (size_t i = 0; i < c.size(); ++i)
        sum[i + 1] = sum[i] + c[i];
    Curve out (c.size());
    for (size_t i = 0; i < c.size(); ++i)
    {
        const size_t a = i > static_cast<size_t> (w) ? i - static_cast<size_t> (w) : 0, b = std::min (c.size(), i + static_cast<size_t> (w));
        out[i] = std::max (0.0f, c[i] - static_cast<float> ((sum[b] - sum[a]) / static_cast<double> (b - a)));
    }
    if (const float top = quantile (out, .985); top > 1e-9f)
        for (auto& x : out)
            x = std::min (1.5f, x / top);
    c = std::move (out);
}

struct Spectrum
{
    Curve low, mid, high, all, loud; // onsets in three bands and together, and the level
    double lowPart = 0, highPart = 0;
};
Spectrum onsets (const std::vector<float>& x, const std::atomic<bool>* stop)
{
    constexpr int order = 10, size = 1 << order;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (static_cast<size_t> (size), juce::dsp::WindowingFunction<float>::hann, false);
    Spectrum s;
    std::vector<float> buf (static_cast<size_t> (size) * 2), was (static_cast<size_t> (size) / 2, 0.0f), was2 = was, now = was;
    const auto bin = [] (double hz) { return static_cast<size_t> (std::lround (hz * size / rate)); };
    const size_t lowA = bin (30), lowB = bin (130), midA = bin (1200), midB = bin (5000), highA = bin (7000), highB = bin (10800);
    double lowSum = 0, highSum = 0, total = 0;
    for (size_t p = 0; p + static_cast<size_t> (size) <= x.size(); p += static_cast<size_t> (hop))
    {
        if (stop != nullptr && *stop)
            return {};
        std::copy_n (x.begin() + static_cast<std::ptrdiff_t> (p), size, buf.begin());
        std::fill (buf.begin() + size, buf.end(), 0.0f);
        window.multiplyWithWindowingTable (buf.data(), static_cast<size_t> (size));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        double a = 0, b = 0, c = 0, d = 0, e = 0;
        for (size_t k = 1; k < static_cast<size_t> (size) / 2; ++k)
        {
            const double m = buf[k];
            e += m * m;
            if (k <= lowB + 1)
                lowSum += m * m;
            if (static_cast<double> (k) * rate / size > 4000)
                highSum += m * m;
            now[k] = static_cast<float> (std::log (1 + 8 * m));
            const double rise = std::max (0.0f, now[k] - was2[k]);
            d += rise;
            if (k >= lowA && k <= lowB)
                a += rise;
            else if (k >= midA && k <= midB)
                b += rise;
            else if (k >= highA && k <= highB)
                c += rise;
        }
        total += e;
        s.low.push_back (static_cast<float> (a));
        s.mid.push_back (static_cast<float> (b));
        s.high.push_back (static_cast<float> (c));
        s.all.push_back (static_cast<float> (d));
        s.loud.push_back (static_cast<float> (std::sqrt (e)));
        std::swap (was2, was);
        std::swap (was, now);
    }
    if (total > 0)
    {
        s.lowPart = lowSum / total;
        s.highPart = highSum / total;
    }
    for (auto* c : { &s.low, &s.mid, &s.high, &s.all })
        sharpen (*c);
    return s;
}

// how strongly the onsets repeat at a tempo, over pieces of the song (a song doesn't keep one phase from end to end)
double pulse (const Curve& e, double bpm, std::initializer_list<std::pair<double, double>> parts)
{
    const size_t piece = static_cast<size_t> (frameRate * 16);
    double score = 0;
    for (auto& [times, weight] : parts)
    {
        const double w = 2 * pi * bpm / 60 * times / frameRate;
        const double cw = std::cos (w), sw = std::sin (w);
        double sum = 0;
        int n = 0;
        for (size_t p = 0; p + piece / 2 < e.size(); p += piece)
        {
            double re = 0, im = 0, c = 1, s = 0;
            const size_t end = std::min (e.size(), p + piece);
            for (size_t i = p; i < end; ++i)
            {
                re += e[i] * c;
                im += e[i] * s;
                const double t = c * cw - s * sw;
                s = s * cw + c * sw;
                c = t;
            }
            sum += std::sqrt (re * re + im * im) / static_cast<double> (end - p);
            ++n;
        }
        score += n > 0 ? weight * sum / n : 0;
    }
    return score;
}

double tempoOf (const Spectrum& s, double& clear)
{
    Curve e (s.all.size());
    for (size_t i = 0; i < e.size(); ++i)
        e[i] = s.low[i] * 1.2f + s.mid[i] + s.high[i] * .5f + s.all[i] * .5f;
    double mean = std::accumulate (e.begin(), e.end(), 0.0) / static_cast<double> (std::max<size_t> (1, e.size()));
    Curve flat (e.size());
    for (size_t i = 0; i < e.size(); ++i)
        flat[i] = e[i] - static_cast<float> (mean);
    // how alike it is to itself, later
    const size_t lags = static_cast<size_t> (frameRate * 5);
    std::vector<float> like (lags + 2, 0.0f);
    for (size_t l = 0; l < like.size(); ++l)
    {
        double sum = 0;
        for (size_t i = 0; i + l < flat.size(); ++i)
            sum += flat[i] * flat[i + l];
        like[l] = static_cast<float> (sum / static_cast<double> (std::max<size_t> (1, flat.size() - l)));
    }
    if (like[0] <= 0)
        return 0;
    double best = 0, bpm = 0, sum = 0;
    int n = 0;
    for (double b = 62; b <= 188; b += .5)
    {
        const double lag = 60 * frameRate / b;
        double v = at (like, lag) + .7 * at (like, lag * 2) + .9 * at (like, lag * 4) + .35 * at (like, lag / 2);
        const double usual = std::log2 (b / 118) / .8;
        v = std::max (0.0, v) * std::exp (-.5 * usual * usual);
        sum += v;
        ++n;
        if (v > best)
        {
            best = v;
            bpm = b;
        }
    }
    if (best <= 0)
        return 0;
    clear = best / (like[0] * 2.95) + .15 * (best / std::max (1e-9, sum / n) - 1);
    // to a hundredth or so
    double fine = 0, was = bpm;
    for (double span : { .025, .004 })
    {
        const double from = was, step = from * span / 24;
        fine = 0;
        for (int i = -24; i <= 24; ++i)
            if (const double b = from + i * step, v = pulse (e, b, { { 1, 1 }, { 2, .8 }, { 4, .6 } }); v > fine)
            {
                fine = v;
                was = b;
            }
    }
    return std::abs (was - std::round (was)) < .2 ? std::round (was) : std::round (was * 10) / 10;
}

// where the beats are, in frames: followed from the loudest part to both ends
std::vector<double> beatsOf (const Spectrum& s, double bpm)
{
    const double period = 60 * frameRate / bpm, length = static_cast<double> (s.all.size());
    const auto score = [&] (double from, int beats)
    {
        double v = 0;
        for (int k = 0; k < beats; ++k)
        {
            const double x = from + k * period;
            v += 1.4 * at (s.low, x) + at (s.mid, x) + .3 * at (s.high, x) + .25 * (at (s.low, x + period / 2) + at (s.mid, x + period / 2) + at (s.high, x + period / 2));
        }
        return v;
    };
    const int some = 16;
    double start = 0, loudest = -1;
    const double across = some * period;
    if (length < across + 2)
        return {};
    for (double p = 0; p + across < length; p += across / 2)
    {
        double v = 0;
        for (double x = p; x < p + across; x += 1)
            v += s.low[static_cast<size_t> (x)] + s.mid[static_cast<size_t> (x)];
        if (v > loudest)
        {
            loudest = v;
            start = p;
        }
    }
    double phase = start, best = -1;
    for (double d = 0; d < period; d += .5)
        if (const double v = score (start + d, some); v > best)
        {
            best = v;
            phase = start + d;
        }
    std::vector<double> beats;
    const auto follow = [&] (double from, int way)
    {
        double x = from;
        std::vector<double> out;
        while (x > -period && x < length)
        {
            double shift = 0, top = score (x, 8) * 1.03;
            for (double d = -period * .06; d <= period * .06; d += .5)
                if (const double v = score (x + d, 8); v > top)
                {
                    top = v;
                    shift = d;
                }
            x += shift * .5;
            for (int k = 0; k < 4; ++k)
                out.push_back (x + k * period);
            x += way * 4 * period;
        }
        return out;
    };
    auto after = follow (phase, 1), before = follow (phase - 4 * period, -1);
    beats.insert (beats.end(), before.begin(), before.end());
    beats.insert (beats.end(), after.begin(), after.end());
    std::sort (beats.begin(), beats.end());
    std::erase_if (beats, [length] (double x) { return x < -2 || x >= length; });
    return beats;
}

using Tones = std::array<double, 12>;
struct Harmony
{
    std::vector<Tones> tones, bass; // for every frame
    double frames = 1; // for each second
};
Harmony harmonyOf (const std::vector<float>& x, const std::atomic<bool>* stop)
{
    constexpr int order = 13, size = 1 << order, step = 2048;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window (static_cast<size_t> (size), juce::dsp::WindowingFunction<float>::hann, false);
    Harmony h;
    h.frames = rate / step;
    std::vector<float> buf (static_cast<size_t> (size) * 2);
    struct Tone { double note, level; };
    std::vector<std::vector<Tone>> found;
    double re = 0, im = 0;
    for (size_t p = 0; p + static_cast<size_t> (size) <= x.size(); p += static_cast<size_t> (step))
    {
        if (stop != nullptr && *stop)
            return {};
        std::copy_n (x.begin() + static_cast<std::ptrdiff_t> (p), size, buf.begin());
        std::fill (buf.begin() + size, buf.end(), 0.0f);
        window.multiplyWithWindowingTable (buf.data(), static_cast<size_t> (size));
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        std::vector<Tone> f;
        for (size_t k = static_cast<size_t> (40 * size / rate); k < static_cast<size_t> (2100 * size / rate); ++k)
            if (buf[k] > buf[k - 1] && buf[k] >= buf[k + 1] && buf[k] > 1e-4f)
            {
                // the peak, between the bins
                const double a = std::log (buf[k - 1] + 1e-9), b = std::log (buf[k] + 1e-9), c = std::log (buf[k + 1] + 1e-9);
                const double off = std::abs (a - 2 * b + c) > 1e-9 ? .5 * (a - c) / (a - 2 * b + c) : 0;
                const double note = 69 + 12 * std::log2 ((static_cast<double> (k) + off) * rate / size / 440), level = std::sqrt (buf[k]);
                f.push_back ({ note, level });
                if (note > 45)
                {
                    re += level * std::cos (2 * pi * note);
                    im += level * std::sin (2 * pi * note);
                }
            }
        found.push_back (std::move (f));
    }
    const double tuning = std::atan2 (im, re) / (2 * pi); // (not every record is at 440)
    for (size_t i = 0; i < found.size(); ++i)
    {
        Tones t {}, b {};
        for (auto [note, level] : found[i])
        {
            const double n = note - tuning, off = std::abs (n - std::round (n));
            if (off > .35)
                continue;
            // (a drum is gone, or somewhere else, a moment later)
            double lasts = 0;
            for (size_t j : { i > 0 ? i - 1 : i + 1, i + 1 })
                if (j < found.size())
                    for (auto& o : found[j])
                        if (std::abs (o.note - note) < .3)
                            lasts = std::max (lasts, o.level);
            level = std::min (level, lasts);
            const auto pc = static_cast<size_t> (((std::lround (n) % 12) + 12) % 12);
            if (n < 52)
                b[pc] += level * (1 - off);
            if (n > 47)
                t[pc] += level * (1 - off) * (n > 84 ? .5 : 1);
        }
        h.tones.push_back (t);
        h.bass.push_back (b);
    }
    return h;
}
Tones sumOf (const std::vector<Tones>& v, double from, double to)
{
    Tones t {};
    for (auto i = static_cast<size_t> (std::max (0.0, std::ceil (from))); i < v.size() && static_cast<double> (i) < to; ++i)
        for (size_t k = 0; k < 12; ++k)
            t[k] += v[i][k];
    return t;
}
void scaled (Tones& t)
{
    const double top = *std::max_element (t.begin(), t.end());
    if (top > 0)
        for (auto& x : t)
            x /= top;
}

void keyOf (const Harmony& h, SongFeel& out)
{
    // how much each step of a key is heard in music in that key
    static constexpr Tones major { 5, 2, 3.5, 2, 4.5, 4, 2, 4.5, 2, 3.5, 1.5, 4 }, minor { 5, 2, 3.5, 4.5, 2, 4, 2, 4.5, 3.5, 2, 3.5, 2 };
    Tones all {};
    const size_t piece = static_cast<size_t> (h.frames * 4) + 1;
    for (size_t i = 0; i < h.tones.size(); i += piece) // (each few seconds count the same)
    {
        auto t = sumOf (h.tones, static_cast<double> (i), static_cast<double> (i + piece)), b = sumOf (h.bass, static_cast<double> (i), static_cast<double> (i + piece));
        if (*std::max_element (t.begin(), t.end()) <= 0)
            continue;
        scaled (t);
        scaled (b);
        for (size_t k = 0; k < 12; ++k)
            all[k] += t[k] + .45 * b[k];
    }
    const double mean = std::accumulate (all.begin(), all.end(), 0.0) / 12;
    if (mean <= 0)
        return;
    double best = -2, second = -2;
    for (int root = 0; root < 12; ++root)
        for (bool m : { false, true })
        {
            const auto& p = m ? minor : major;
            const double pm = std::accumulate (p.begin(), p.end(), 0.0) / 12;
            double xy = 0, xx = 0, yy = 0;
            for (int k = 0; k < 12; ++k)
            {
                const double a = all[static_cast<size_t> ((root + k) % 12)] - mean, b = p[static_cast<size_t> (k)] - pm;
                xy += a * b;
                xx += a * a;
                yy += b * b;
            }
            const double r = xy / std::sqrt (std::max (1e-12, xx * yy));
            const bool relative = out.key >= 0 && m != out.minor && (m ? (root + 3) % 12 == out.key : (out.key + 3) % 12 == root);
            if (r > best)
            {
                second = relative ? second : best;
                best = r;
                out.key = root;
                out.minor = m;
            }
            else if (r > second && ! relative)
                second = r;
        }
    out.keySure = best > .6 && best - second > .04;
    if (best < .3)
        out.key = -1;
}

String clock (double seconds)
{
    const int s = static_cast<int> (std::lround (seconds));
    return String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2);
}

// a rhythm from how strong each of the 16 steps is
String hitsOf (const std::array<double, 16>& v, double share, int most)
{
    std::array<double, 16> sorted = v;
    std::sort (sorted.begin(), sorted.end(), std::greater<>());
    const double top = (sorted[0] + sorted[1]) / 2, rest = std::accumulate (sorted.begin() + 8, sorted.end(), 0.0) / 8;
    if (top < .12 || top < rest * 1.5)
        return {};
    const double line = std::max (rest + (top - rest) * share, sorted[static_cast<size_t> (std::min (15, most))]);
    String s;
    for (double x : v)
        s << (x > line ? "x" : "-");
    return s.containsChar ('x') ? s : String();
}
double alike (const String& a, const String& b)
{
    if (a.length() != 16 || b.length() != 16)
        return .3;
    int both = 0, one = 0;
    for (int i = 0; i < 16; ++i)
    {
        const bool x = a[i] != '-', y = b[i] != '-';
        both += x && y ? 1 : 0;
        one += x || y ? 1 : 0;
    }
    return one > 0 ? static_cast<double> (both) / one : .3;
}
} // namespace

String songName (const String& file)
{
    std::wstring w (file.replaceCharacter ('_', ' ').toWideCharPointer());
    w = std::regex_replace (w, std::wregex (L"[\\(\\[][^\\)\\]]*[\\)\\]]"), L" ");
    w = std::regex_replace (w, std::wregex (L"^\\s*\\d{1,3}\\s*[-.)]+\\s*|\\b(official|lyrics?|audio|video|hd|hq|\\d{3} ?kbps)\\b", std::regex::icase), L" ");
    const auto s = String (w.c_str()).trim().trimCharactersAtEnd (" -|").trim();
    const auto clean = juce::StringArray::fromTokens (s.isEmpty() ? file : s, " ", "");
    juce::StringArray parts;
    for (auto& p : clean)
        if (p.isNotEmpty())
            parts.add (p);
    return parts.joinIntoString (" ").replaceCharacters ("*`", "  ").trim().substring (0, 80);
}

SongFeel songFeel (const std::vector<std::vector<float>>& channels, double sampleRate, const String& name, const std::atomic<bool>* stop)
{
    SongFeel out;
    out.name = name;
    if (channels.empty() || channels[0].empty() || sampleRate <= 0)
        return out;
    out.seconds = static_cast<double> (channels[0].size()) / sampleRate;
    // one channel, at a rate that's quick to work with; at most ten minutes
    std::vector<float> x;
    {
        const size_t n = std::min (channels[0].size(), static_cast<size_t> (sampleRate * 600));
        std::vector<float> mono (n);
        for (size_t i = 0; i < n; ++i)
            mono[i] = channels.size() > 1 && i < channels[1].size() ? (channels[0][i] + channels[1][i]) * .5f : channels[0][i];
        const double ratio = sampleRate / rate;
        if (ratio > 1)
        {
            juce::IIRCoefficients c = juce::IIRCoefficients::makeLowPass (sampleRate, rate * .46, .54);
            juce::IIRCoefficients c2 = juce::IIRCoefficients::makeLowPass (sampleRate, rate * .46, 1.31);
            juce::IIRFilter a, b;
            a.setCoefficients (c);
            b.setCoefficients (c2);
            a.processSamples (mono.data(), static_cast<int> (n));
            b.processSamples (mono.data(), static_cast<int> (n));
        }
        x.resize (static_cast<size_t> (static_cast<double> (n) / ratio));
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float> (at (mono, static_cast<double> (i) * ratio));
    }
    // the same level for every song; the silence at the ends isn't part of it
    {
        float top = 0;
        for (float v : x)
            top = std::max (top, std::abs (v));
        if (top < 1e-4f)
            return out;
        for (auto& v : x)
            v = std::isfinite (v) ? v / top : 0.0f;
    }
    out.sound = mix::measure (channels[0], channels.size() > 1 ? channels[1] : channels[0], sampleRate, stop, false);
    if (name.isEmpty())
        out.sound.lufs = -100;
    const auto s = onsets (x, stop);
    const auto h = harmonyOf (x, stop);
    if ((stop != nullptr && *stop) || s.all.size() < static_cast<size_t> (frameRate * 5))
        return out;
    out.low = std::clamp (s.lowPart, 0.0, 1.0);
    out.bright = std::clamp (s.highPart * 12, 0.0, 1.0);
    keyOf (h, out);

    double clear = 0;
    const double bpm = tempoOf (s, clear);
    const auto beats = bpm > 0 ? beatsOf (s, bpm) : std::vector<double>();
    if (beats.size() < 12 || clear < .12)
        return out;
    out.bpm = bpm;
    out.sure = clear > .3;
    const double period = 60 * frameRate / bpm, toHarmony = h.frames / frameRate;

    // which beat a bar starts on: the kick is on one, the snare isn't, and chords change there
    int one = 0;
    {
        std::array<double, 4> low {}, mid {}, change {};
        for (size_t i = 0; i + 1 < beats.size(); ++i)
        {
            low[i % 4] += peakAt (s.low, beats[i], 2);
            mid[i % 4] += peakAt (s.mid, beats[i], 2);
            if (i > 0)
            {
                auto a = sumOf (h.tones, beats[i - 1] * toHarmony, beats[i] * toHarmony), b = sumOf (h.tones, beats[i] * toHarmony, beats[i + 1] * toHarmony);
                const auto ba = sumOf (h.bass, beats[i - 1] * toHarmony, beats[i] * toHarmony), bb = sumOf (h.bass, beats[i] * toHarmony, beats[i + 1] * toHarmony);
                for (size_t k = 0; k < 12; ++k)
                {
                    a[k] += ba[k];
                    b[k] += bb[k];
                }
                scaled (a);
                scaled (b);
                for (size_t k = 0; k < 12; ++k)
                    change[i % 4] += std::abs (a[k] - b[k]);
            }
        }
        const auto even = [] (std::array<double, 4>& v)
        {
            const double m = std::accumulate (v.begin(), v.end(), 0.0) / 4;
            for (auto& q : v)
                q = m > 0 ? q / m - 1 : 0;
        };
        even (low);
        even (mid);
        even (change);
        double best = -1e9;
        for (int o = 0; o < 4; ++o)
        {
            const auto v = [o] (const std::array<double, 4>& a, int k) { return a[static_cast<size_t> ((o + k) % 4)]; };
            const double snare = std::max (v (mid, 1) + v (mid, 3) - v (mid, 0) - v (mid, 2), 1.5 * v (mid, 2) - .5 * (v (mid, 0) + v (mid, 1) + v (mid, 3)));
            const double score = 1.6 * v (low, 0) + 2.2 * v (change, 0) + .8 * snare - .5 * v (low, 1) - .5 * v (low, 3);
            if (score > best)
            {
                best = score;
                one = o;
            }
        }
    }
    const int bars = (static_cast<int> (beats.size()) - one) / 4;
    const auto beat = [&] (int bar, int k)
    {
        const size_t i = static_cast<size_t> (one + bar * 4 + k);
        return i < beats.size() ? beats[i] : beats.back() + period * static_cast<double> (i - beats.size() + 1);
    };
    // how loud each bar is
    std::vector<float> loud;
    for (int b = 0; b < bars; ++b)
    {
        double sum = 0;
        int n = 0;
        for (auto i = static_cast<size_t> (std::max (0.0, beat (b, 0))); i < s.loud.size() && static_cast<double> (i) < beat (b + 1, 0); ++i, ++n)
            sum += s.loud[i] * s.loud[i];
        loud.push_back (n > 0 ? static_cast<float> (std::sqrt (sum / n)) : 0.0f);
    }
    const float half = quantile (loud, .5), full = std::max (1e-6f, quantile (loud, .95));

    // the drums, over the bars where everything plays
    std::array<double, 16> low {}, mid {}, high {}, late {};
    int counted = 0;
    double hits = 0;
    for (int b = 0; b < bars; ++b)
    {
        if (loud[static_cast<size_t> (b)] < half * .95f)
            continue;
        ++counted;
        for (int k = 0; k < 16; ++k)
        {
            const double p = beat (b, k / 4) + (k % 4) * period / 4;
            const auto i = static_cast<size_t> (k);
            // (an off-beat step may come late: that's swing)
            const double around = 1.5;
            const auto strongest = [&] (const Curve& c) { return std::max (peakAt (c, p, around), k % 2 == 1 ? peakAt (c, p + period * .06, around) : 0.0); };
            const double l = strongest (s.low), m = strongest (s.mid), t = strongest (s.high);
            low[i] += l * (.35 + .65 * std::min (1.0, strongest (s.all) + .4 * m));
            mid[i] += std::sqrt (m * std::max (t, .25 * m));
            high[i] += t;
            hits += peakAt (s.all, p, around) > .35 ? 1 : 0;
        }
        for (int d = 0; d < 16; ++d) // where between on time and half a step late the off-beat 16ths are
            for (int k = 1; k < 16; k += 2)
            {
                const double p = beat (b, k / 4) + (k % 4) * period / 4 + d / 15.0 * period / 8;
                late[static_cast<size_t> (d)] += at (s.high, p) + .6 * at (s.mid, p) + .4 * at (s.low, p);
            }
    }
    if (counted > 0)
    {
        for (auto* v : { &low, &mid, &high })
            for (auto& q : *v)
                q /= counted;
        out.busy = hits / counted / 4;
        out.kick = hitsOf (low, .5, 8);
        // (what the kick is heard in as well isn't a snare)
        auto snare = mid;
        for (size_t k = 0; k < 16; ++k)
            snare[k] = std::max (0.0, mid[k] - .45 * low[k]);
        out.snare = hitsOf (snare, .55, 5);
        out.hat = hitsOf (high, .3, 16);
        const auto top = static_cast<size_t> (std::max_element (late.begin(), late.end()) - late.begin());
        const double mean = std::accumulate (late.begin(), late.end(), 0.0) / 16;
        if (top >= 2 && late[top] > 1.3 * mean && late[top] > 1.5 * late[0])
            out.swing = std::round (std::min (.45, static_cast<double> (top) / 15) * 50) / 50;
    }

    // the chords: a phrase of four bars, laid over itself
    if (out.key >= 0 && bars >= 4)
    {
        const auto& scale = *model::scaleSteps (out.minor ? "minor" : "major");
        std::array<Tones, 4> t {}, bass {};
        std::array<double, 4> jump {};
        for (int b = 0; b < bars; ++b)
        {
            auto a = sumOf (h.tones, (beat (b, 0) + period * .3) * toHarmony, beat (b + 1, 0) * toHarmony), c = sumOf (h.bass, (beat (b, 0) + period * .1) * toHarmony, beat (b + 1, 0) * toHarmony);
            scaled (a);
            scaled (c);
            for (size_t k = 0; k < 12; ++k)
            {
                t[static_cast<size_t> (b % 4)][k] += a[k];
                bass[static_cast<size_t> (b % 4)][k] += c[k];
            }
            if (b > 0)
                jump[static_cast<size_t> (b % 4)] += std::abs (loud[static_cast<size_t> (b)] - loud[static_cast<size_t> (b - 1)]) / full;
        }
        std::array<int, 4> degree {};
        for (size_t b = 0; b < 4; ++b)
        {
            scaled (t[b]);
            scaled (bass[b]);
            double best = -1e9;
            for (int d = 0; d < 7; ++d)
            {
                const auto pc = [&] (int k) { return static_cast<size_t> ((out.key + scale[static_cast<size_t> ((d + k) % 7)]) % 12); };
                double v = 1.1 * t[b][pc (0)] + t[b][pc (2)] + .9 * t[b][pc (4)] + .8 * bass[b][pc (0)] + .2 * bass[b][pc (4)];
                for (int k = 0; k < 12; ++k)
                    if (static_cast<size_t> (k) != pc (0) && static_cast<size_t> (k) != pc (2) && static_cast<size_t> (k) != pc (4))
                        v -= .3 * t[b][static_cast<size_t> (k)];
                if (d == (out.minor ? 1 : 6)) // (the diminished one is rare)
                    v -= .35;
                if (v > best)
                {
                    best = v;
                    degree[b] = d;
                }
            }
        }
        // where the phrase starts: the song changes there, and it likes to start at home
        size_t first = 0;
        double best = -1;
        for (size_t o = 0; o < 4; ++o)
            if (const double v = jump[o] / std::max (1, bars / 4) + (degree[o] == 0 ? .08 : 0); v > best)
            {
                best = v;
                first = o;
            }
        for (size_t k = 0; k < 4; ++k)
            out.chords.push_back (degree[(first + k) % 4]);
        if (out.chords[0] == out.chords[2] && out.chords[1] == out.chords[3])
            out.chords.resize (out.chords[0] == out.chords[1] ? 1 : 2);
    }

    // where it grows
    for (int b = 0; b < bars; b += 4)
    {
        float sum = 0;
        int n = 0;
        for (int k = b; k < std::min (bars, b + 4); ++k, ++n)
            sum += loud[static_cast<size_t> (k)];
        out.energy.push_back (std::min (1.0f, sum / static_cast<float> (std::max (1, n)) / full));
    }
    const auto when = [&] (size_t four) { return clock (std::max (0.0, beat (static_cast<int> (four) * 4, 0)) / frameRate); };
    if (out.energy.size() >= 6)
    {
        const auto& e = out.energy;
        size_t big = 0;
        while (big < e.size() && e[big] < .8f)
            ++big;
        if (big > 0 && big < e.size() && e[0] < .65f)
            out.shape.add ("it starts quietly and is at full strength from " + when (big));
        size_t down = 0;
        float least = 1;
        for (size_t i = big + 1; i + 1 < e.size(); ++i)
            if (e[i] < least)
            {
                least = e[i];
                down = i;
            }
        if (down > 0 && least < .62f && *std::max_element (e.begin() + static_cast<std::ptrdiff_t> (down), e.end()) > .8f)
        {
            size_t back = down;
            while (back < e.size() && e[back] < .8f)
                ++back;
            out.shape.add ("it pulls back around " + when (down) + (back < e.size() ? " and comes back at " + when (back) : String()));
        }
    }

    // which style of the table it's closest to
    double best = -1;
    for (auto& g : genreStyles())
    {
        double usual = 0;
        static const std::map<String, double> speeds { { "house", 124 }, { "techno", 130 }, { "trance", 138 }, { "drum and bass", 172 }, { "trap", 140 }, { "drill", 142 }, { "phonk", 130 }, { "hip hop", 90 }, { "lofi", 82 }, { "R&B", 74 }, { "reggaeton", 96 },
                                                      { "afro", 104 }, { "amapiano", 112 }, { "jersey club", 140 }, { "UK garage", 132 }, { "dubstep", 140 }, { "disco", 118 }, { "funk", 104 }, { "rock", 124 }, { "metal", 160 }, { "synthwave", 100 }, { "hyperpop", 160 },
                                                      { "pop", 112 }, { "jazz", 120 }, { "bossa nova", 130 }, { "cinematic", 80 }, { "reggae", 76 }, { "country", 108 } };
        if (const auto it = speeds.find (g.id); it != speeds.end())
            usual = it->second;
        double near = 0;
        for (double times : { 1.0, 2.0, .5 })
        {
            const double d = std::log2 (out.bpm * times / usual) / .12;
            near = std::max (near, std::exp (-.5 * d * d) * (times > 1.5 || times < .75 ? .7 : 1));
        }
        double drums = 0;
        for (auto& p : g.grooves)
        {
            String k, sn, hh;
            for (auto& [role, st] : p)
            {
                k = role == "kick" ? st : k;
                sn = role == "snare" || role == "clap" ? st : sn;
                hh = role == "hat" || role == "openhat" ? st : hh;
            }
            drums = std::max (drums, 1.2 * alike (out.kick, k) + alike (out.snare, sn) + .5 * alike (out.hat, hh));
        }
        double v = 1.6 * near + drums;
        const bool deep = g.soundsFor ("bass").joinIntoString (" ").contains ("808") || juce::StringArray { "dubstep", "drum and bass", "amapiano" }.contains (g.id);
        v += (deep ? 1 : -1) * std::clamp ((out.low - .35) * .8, -.25, .25);
        if (out.key >= 0 && g.scale.isNotEmpty() && (g.scale == "major") == out.minor)
            v -= .15;
        if (out.swing > .12 && juce::StringArray { "hip hop", "lofi", "R&B", "UK garage", "jazz", "reggae" }.contains (g.id))
            v += .25;
        if (juce::StringArray { "metal", "hyperpop", "bossa nova", "country", "jersey club", "cinematic", "phonk", "amapiano" }.contains (g.id)) // (only when it really looks like it)
            v -= .3;
        if (v > best)
        {
            best = v;
            out.genre = g.id;
        }
    }
    return out;
}

Style SongFeel::style (const Style* sounds) const
{
    Style s;
    if (sounds != nullptr)
        s = *sounds;
    else if (const auto* g = genreStyle (genre.isNotEmpty() ? genre : String ("pop")))
        s = *g;
    if (sounds == nullptr)
        s.genre = s.id;
    s.id = "heard";
    s.name = name.isNotEmpty() ? name : String ("that song");
    s.lo = s.hi = std::clamp (bpm > 0 ? bpm : 110.0, 40.0, 240.0);
    s.swing = swing;
    if (key >= 0)
    {
        s.key = key;
        s.scale = minor ? "minor" : "major";
    }
    if (! chords.empty())
        s.chords = { chords };
    // its drums, with the genre's extras; what wasn't clear stays the genre's
    if (kick.isNotEmpty())
        for (auto& g : s.grooves)
        {
            bool back = false;
            for (auto& [role, st] : g)
            {
                if (role == "kick")
                    st = kick;
                else if ((role == "snare" || role == "clap") && snare.isNotEmpty())
                {
                    st = snare;
                    back = true;
                }
                else if (role == "hat" && hat.isNotEmpty())
                    st = hat;
            }
            if (! back && snare.isNotEmpty() && s.soundsFor ("snare").size() + s.soundsFor ("clap").size() > 0)
                g.emplace_back (s.soundsFor ("snare").isEmpty() ? "clap" : "snare", snare);
        }
    // dark or bright, close or far
    const auto tone = String (std::clamp (.34 + bright * .45, .3, .75), 2);
    if (! s.mix.contains ("tone"))
        s.mix << (s.mix.isEmpty() ? "" : " | ") << "chords tone " << tone;
    s.why = "about " + String (s.lo) + " BPM" + (key >= 0 ? ", " + model::noteNames()[static_cast<size_t> (key)] + " " + s.scale : String()) + ", closest to " + s.genre
          + (swing > .1 ? ", with some swing" : "") + (low > .45 ? ", with a heavy low end" : "") + (bright < .15 ? " and a dark sound" : bright > .55 ? " and a bright sound" : "");
    return s;
}

String SongFeel::about() const
{
    String t;
    t << "**" << (name.isNotEmpty() ? name : String ("That song")) << "**, as far as I can tell:\n\n";
    if (bpm > 0)
        t << "- Tempo: about **" << String (bpm) << " BPM**" << (sure ? "" : " (the beat isn't very clear)") << (bpm >= 130 ? ", or half that if you count it slowly" : bpm < 84 ? ", or double if you count it fast" : "") << (swing > .1 ? ", with swing" : "") << "\n";
    else
        t << "- Tempo: I couldn't find a steady beat\n";
    if (key >= 0)
    {
        const auto name1 = model::noteNames()[static_cast<size_t> (key)] + (minor ? " minor" : " major");
        const auto name2 = model::noteNames()[static_cast<size_t> ((key + (minor ? 3 : 9)) % 12)] + (minor ? " major" : " minor");
        t << "- Key: " << (keySure ? "**" + name1 + "**" : "probably **" + name1 + "**, or " + name2 + ", which has the same notes") << "\n";
        if (! chords.empty())
        {
            const auto& sc = *model::scaleSteps (minor ? "minor" : "major");
            juce::StringArray n;
            for (int d : chords)
            {
                const int root = sc[static_cast<size_t> (d % 7)], third = (sc[static_cast<size_t> ((d + 2) % 7)] - root + 12) % 12, fifth = (sc[static_cast<size_t> ((d + 4) % 7)] - root + 12) % 12;
                n.add (model::noteNames()[static_cast<size_t> ((key + root) % 12)] + (fifth == 6 ? "dim" : third == 3 ? "m" : ""));
            }
            t << "- Chords: something like " << n.joinIntoString (String (juce::CharPointer_UTF8 (" \xe2\x80\x93 "))) << "\n";
        }
    }
    if (genre.isNotEmpty())
        t << "- Drums: closest to **" << genre << "**" << (busy > 3 ? ", and busy" : busy < 1.3 && busy > 0 ? ", with a lot of space" : "") << "\n";
    t << "- Sound: " << (low > .45 ? "a heavy low end" : low < .15 ? "light on bass" : "a balanced low end") << ", " << (bright < .15 ? "dark on top" : bright > .55 ? "bright on top" : "neither dark nor very bright") << "\n";
    if (! shape.isEmpty())
        t << "- Build-up: " << shape.joinIntoString (", and ") << "\n";
    return t.trimEnd();
}
} // namespace bb::assistant
