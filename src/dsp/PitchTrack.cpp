#include "dsp/PitchTrack.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
// resample to 16 kHz for analysis (a short box filter first keeps the highs from folding back)
std::vector<float> to16k (const std::vector<float>& x, double sr)
{
    const double R = 16000, step = sr / R;
    const auto n = static_cast<size_t> (std::floor (x.size() / step));
    const int w = std::max (1, static_cast<int> (std::lround (step)));
    std::vector<float> y (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double p = i * step;
        const auto a = static_cast<long> (std::floor (p));
        double s = 0;
        int k = 0;
        for (long j = a - (w >> 1); j <= a + (w >> 1); ++j)
            if (j >= 0 && j < static_cast<long> (x.size()))
            {
                s += x[static_cast<size_t> (j)];
                ++k;
            }
        y[i] = k > 0 ? static_cast<float> (s / k) : 0.0f;
    }
    return y;
}
} // namespace

PitchTrack analyzePitch (const std::vector<float>& x, double sr)
{
    constexpr double R = 16000;
    const auto y = to16k (x, sr);
    constexpr int hop = 160, W = 320;
    const int minLag = static_cast<int> (R / 1050), maxLag = static_cast<int> (R / 62);
    const int nF = std::max (1, static_cast<int> (y.size() / hop));
    PitchTrack t;
    t.f0.assign (static_cast<size_t> (nF), 0.0f);
    t.conf.assign (static_cast<size_t> (nF), 0.0f);
    t.rms.assign (static_cast<size_t> (nF), 0.0f);
    std::vector<double> d (static_cast<size_t> (maxLag + 2));
    const auto at = [&y] (long i) { return i >= 0 && i < static_cast<long> (y.size()) ? static_cast<double> (y[static_cast<size_t> (i)]) : 0.0; };
    for (int f = 0; f < nF; ++f)
    {
        const long s0 = static_cast<long> (f) * hop - (W >> 1);
        double e = 0;
        for (int j = 0; j < W; ++j)
            e += at (s0 + j) * at (s0 + j);
        t.rms[static_cast<size_t> (f)] = static_cast<float> (std::sqrt (e / W));
        if (s0 < 0 || s0 + W + maxLag >= static_cast<long> (y.size()) || t.rms[static_cast<size_t> (f)] < 1e-4f)
            continue;
        d[0] = 0;
        double run = 0;
        int best = -1;
        for (int tau = 1; tau <= maxLag; ++tau)
        {
            double acc = 0;
            for (int j = 0; j < W; ++j)
            {
                const double q = y[static_cast<size_t> (s0 + j)] - y[static_cast<size_t> (s0 + j + tau)];
                acc += q * q;
            }
            run += acc;
            d[static_cast<size_t> (tau)] = run > 0 ? acc * tau / run : 1; // cumulative mean normalised difference
        }
        for (int tau = minLag; tau < maxLag; ++tau)
            if (d[static_cast<size_t> (tau)] < .15 && d[static_cast<size_t> (tau)] <= d[static_cast<size_t> (tau + 1)])
            {
                best = tau;
                break;
            }
        if (best < 0)
        {
            double m = 1e9;
            for (int tau = minLag; tau < maxLag; ++tau)
                if (d[static_cast<size_t> (tau)] < m)
                {
                    m = d[static_cast<size_t> (tau)];
                    best = tau;
                }
            if (m > .35)
                best = -1;
        }
        if (best > 0)
        {
            const double a = d[static_cast<size_t> (best - 1)], b = d[static_cast<size_t> (best)], c = d[static_cast<size_t> (best + 1)], den = a - 2 * b + c;
            const double sh = den != 0 ? .5 * (a - c) / den : 0;
            t.f0[static_cast<size_t> (f)] = static_cast<float> (R / (best + std::clamp (sh, -.5, .5)));
            t.conf[static_cast<size_t> (f)] = static_cast<float> (1 - b);
        }
    }
    // quiet frames are unvoiced; then a median clean-up removes single-frame octave slips
    float mx = 0;
    for (auto v : t.rms)
        mx = std::max (mx, v);
    for (size_t i = 0; i < t.f0.size(); ++i)
        if (t.rms[i] < mx * .02f || t.conf[i] < .55f)
            t.f0[i] = 0;
    auto out = t.f0;
    const auto& f0 = t.f0;
    for (int i = 0; i < nF; ++i)
    {
        const auto fi = f0[static_cast<size_t> (i)];
        if (fi == 0)
            continue;
        std::vector<float> nb;
        int close = 0;
        for (int j = i - 3; j <= i + 3; ++j)
            if (j >= 0 && j < nF && f0[static_cast<size_t> (j)] != 0)
            {
                nb.push_back (f0[static_cast<size_t> (j)]);
                if (j != i && std::abs (std::log2 (f0[static_cast<size_t> (j)] / fi)) < .25)
                    ++close;
            }
        std::sort (nb.begin(), nb.end());
        const double med = nb[nb.size() >> 1], r = fi / med;
        if (r > 1.8 && r < 2.2)
            out[static_cast<size_t> (i)] = fi / 2;
        else if (r > .45 && r < .56)
            out[static_cast<size_t> (i)] = fi * 2;
        else if (nb.size() < 3 || (close < 2 && std::abs (std::log2 (r)) > .3))
            out[static_cast<size_t> (i)] = 0;
    }
    // bridge tiny unvoiced gaps inside a held note
    for (int i = 1; i < nF - 2; ++i)
        if (out[static_cast<size_t> (i)] == 0 && out[static_cast<size_t> (i - 1)] != 0)
        {
            int j = i;
            while (j < nF && out[static_cast<size_t> (j)] == 0 && j - i < 3)
                ++j;
            if (j < nF && out[static_cast<size_t> (j)] != 0 && j - i < 3 && std::abs (std::log2 (out[static_cast<size_t> (j)] / out[static_cast<size_t> (i - 1)])) < .1)
                for (int k = i; k < j; ++k)
                    out[static_cast<size_t> (k)] = out[static_cast<size_t> (i - 1)];
        }
    t.f0 = std::move (out);
    return t;
}
} // namespace bb::dsp
