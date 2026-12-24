#include "dsp/Loudness.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr int taps = 16; // for each of the interpolator's phases
double toDb (double power) { return 10 * std::log10 (std::max (power, 1e-30)); }
} // namespace

LoudnessMeter::LoudnessMeter (double sampleRate, bool truePeaks) : sr (sampleRate), peaks (truePeaks), partLength (static_cast<int> (std::lround (sampleRate * .1)))
{
    // BS.1770's two filters, from their analogue values so they fit any sample rate
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = .7071752369554196, K1 = std::tan (pi * f0 / sr), Vh = std::pow (10.0, G / 20), Vb = std::pow (Vh, .4996667741545416);
        const double a0 = 1 + K1 / Q + K1 * K1;
        k.b[0][0] = (Vh + Vb * K1 / Q + K1 * K1) / a0, k.b[0][1] = 2 * (K1 * K1 - Vh) / a0, k.b[0][2] = (Vh - Vb * K1 / Q + K1 * K1) / a0;
        k.a[0][0] = 2 * (K1 * K1 - 1) / a0, k.a[0][1] = (1 - K1 / Q + K1 * K1) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = .5003270373238773, K1 = std::tan (pi * f0 / sr), a0 = 1 + K1 / Q + K1 * K1;
        k.b[1][0] = 1, k.b[1][1] = -2, k.b[1][2] = 1;
        k.a[1][0] = 2 * (K1 * K1 - 1) / a0, k.a[1][1] = (1 - K1 / Q + K1 * K1) / a0;
    }
    for (int p = 0; p < 4; ++p)
        for (int i = 0; i < taps; ++i)
        {
            const double x = i - (taps / 2 - 1) - p * .25; // a windowed sinc
            const double w = .5 + .5 * std::cos (pi * x / (taps / 2 + .5));
            phases[static_cast<size_t> (p)].push_back (static_cast<float> (std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * x) / (pi * x) * w));
        }
    window.resize (4096);
    for (size_t i = 0; i < window.size(); ++i)
        window[i] = static_cast<float> (.5 - .5 * std::cos (2 * pi * static_cast<double> (i) / static_cast<double> (window.size())));
    frame.assign (4096, 0.0f);
    work.resize (4096);
}

void LoudnessMeter::add (const float* left, const float* right, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const float x[2] { left[i], right[i] };
        double e = 0;
        for (int c = 0; c < 2; ++c)
        {
            double v = x[c];
            for (int s = 0; s < 2; ++s)
            {
                auto* z = k.z[s][c];
                const double y = k.b[s][0] * v + z[0];
                z[0] = k.b[s][1] * v - k.a[s][0] * y + z[1];
                z[1] = k.b[s][2] * v - k.a[s][1] * y;
                v = y;
            }
            e += v * v;
        }
        sum += e;
        if (++inPart == partLength)
        {
            parts.push_back (sum / partLength);
            sum = 0;
            inPart = 0;
        }
        const double m = .5 * (x[0] + x[1]), d = .5 * (x[0] - x[1]);
        mid += m * m;
        side += d * d;
        frame[static_cast<size_t> (inFrame)] = static_cast<float> (m);
        if (++inFrame == static_cast<int> (frame.size()))
        {
            spectrum();
            inFrame = 0;
        }
        top = std::max ({ top, std::abs (x[0]), std::abs (x[1]) });
        if (peaks)
        {
            past[0][static_cast<size_t> (pastAt)] = x[0];
            past[1][static_cast<size_t> (pastAt)] = x[1];
            // (only where it could matter: near the highest so far)
            for (int c = 0; c < 2; ++c)
            {
                const auto& h = past[static_cast<size_t> (c)];
                if (std::abs (h[static_cast<size_t> ((pastAt - taps / 2) & 63)]) + std::abs (h[static_cast<size_t> ((pastAt - taps / 2 + 1) & 63)]) < top)
                    continue;
                for (size_t p = 1; p < 4; ++p)
                {
                    float y = 0;
                    for (int j = 0; j < taps; ++j)
                        y += phases[p][static_cast<size_t> (j)] * h[static_cast<size_t> ((pastAt - (taps - 1) + j) & 63)];
                    top = std::max (top, std::abs (y));
                }
            }
            pastAt = (pastAt + 1) & 63;
        }
    }
    total += n;
}

void LoudnessMeter::spectrum()
{
    const auto n = frame.size();
    for (size_t i = 0; i < n; ++i)
        work[i] = { static_cast<double> (frame[i] * window[i]), 0.0 };
    fft.forward (work.data());
    for (size_t i = 1; i < n / 2; ++i)
    {
        const double f = static_cast<double> (i) * sr / static_cast<double> (n);
        const int b = static_cast<int> (std::floor (std::log2 (f / 31.25) + .5));
        if (b >= 0 && b < bandCount)
            power[static_cast<size_t> (b)] += std::norm (work[i]);
        else if (b < 0)
            power[0] += f > 18 ? std::norm (work[i]) : 0;
    }
}

double LoudnessMeter::integrated() const
{
    // 400 ms blocks, four a second... each 100 ms further; first those above -70, then those within 10 of the rest
    if (parts.size() < 4)
    {
        double e = 0;
        for (double p : parts)
            e += p;
        return parts.empty() || e <= 1e-10 ? -100 : -.691 + toDb (e / static_cast<double> (parts.size()));
    }
    std::vector<double> blocks;
    for (size_t i = 0; i + 4 <= parts.size(); ++i)
        blocks.push_back ((parts[i] + parts[i + 1] + parts[i + 2] + parts[i + 3]) / 4);
    const auto mean = [&blocks] (double gate)
    {
        double e = 0;
        size_t c = 0;
        for (double b : blocks)
            if (-.691 + toDb (b) > gate)
            {
                e += b;
                ++c;
            }
        return c == 0 ? 0.0 : e / static_cast<double> (c);
    };
    const double first = mean (-70);
    if (first <= 0)
        return -100;
    const double second = mean (-.691 + toDb (first) - 10);
    return second <= 0 ? -100 : -.691 + toDb (second);
}

double LoudnessMeter::loudest (double secs) const
{
    const auto w = std::min (parts.size(), static_cast<size_t> (std::max (1.0, std::round (secs * 10))));
    if (w == 0)
        return -100;
    double e = 0, best = 0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        e += parts[i] - (i >= w ? parts[i - w] : 0.0);
        if (i + 1 >= w)
            best = std::max (best, e);
    }
    return best <= 1e-12 ? -100 : -.691 + toDb (best / static_cast<double> (w));
}

double LoudnessMeter::truePeakDb() const { return top <= 1e-9f ? -180 : 20 * std::log10 (static_cast<double> (top)); }

double LoudnessMeter::playing() const
{
    const double gate = std::max (-70.0, loudest (.4) - 30);
    const auto c = std::count_if (parts.begin(), parts.end(), [gate] (double p) { return -.691 + toDb (p) > gate; });
    return parts.empty() ? 0 : static_cast<double> (c) / static_cast<double> (parts.size());
}

std::array<double, LoudnessMeter::bandCount> LoudnessMeter::bands() const
{
    double all = 0;
    for (double p : power)
        all += p;
    std::array<double, bandCount> out {};
    for (size_t i = 0; i < power.size(); ++i)
        out[i] = std::max (-90.0, all > 0 ? toDb (power[i] / all) : -90.0);
    return out;
}

double LoudnessMeter::sideShare() const { return mid + side <= 1e-12 ? 0 : side / (mid + side); }
} // namespace bb::dsp
