#include "vocals/Feedback.h"

#include "dsp/VocalDsp.h"

#include <algorithm>
#include <cmath>

namespace bb::vocals
{
Howl howl (const float* x, int n, double sampleRate)
{
    Howl h;
    if (n < 64 || (n & (n - 1)) != 0 || sampleRate <= 0)
        return h;
    std::vector<double> re (static_cast<size_t> (n)), im (static_cast<size_t> (n), 0.0);
    double sum = 0;
    for (int i = 0; i < n; ++i)
    {
        sum += static_cast<double> (x[i]) * x[i];
        re[static_cast<size_t> (i)] = x[i] * (.5 - .5 * std::cos (2 * 3.14159265358979 * i / n));
    }
    h.rms = std::sqrt (sum / n);
    dsp::vdsp::fft (re, im, false);
    std::vector<double> mag (static_cast<size_t> (n / 2));
    for (size_t i = 0; i < mag.size(); ++i)
        mag[i] = std::hypot (re[i], im[i]);
    const auto lo = static_cast<size_t> (1000.0 * n / sampleRate), hi = std::min (mag.size() - 1, static_cast<size_t> (12000.0 * n / sampleRate));
    size_t k = lo;
    for (size_t i = lo; i <= hi; ++i)
        if (mag[i] > mag[k])
            k = i;
    auto sorted = mag;
    std::nth_element (sorted.begin(), sorted.begin() + static_cast<long> (sorted.size() / 2), sorted.end());
    const double median = sorted[sorted.size() / 2] + 1e-12;
    h.freq = k * sampleRate / n;
    h.tonality = mag[k] / median;
    return h;
}

bool FeedbackWatch::update (const Howl& h, double dt)
{
    // a loud, very pure tone that stays at one frequency (within a few per cent)
    const bool howling = h.rms > .05 && h.tonality > 400 && (lastFreq <= 0 || std::abs (h.freq - lastFreq) < lastFreq * .03);
    lastFreq = h.tonality > 400 ? h.freq : 0;
    held = howling ? held + dt : 0;
    return held >= .6;
}
} // namespace bb::vocals
