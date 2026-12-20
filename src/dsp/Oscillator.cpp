#include "dsp/Oscillator.h"

#include "dsp/Biquad.h" // quantum

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <mutex>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;

// In-place radix-2 FFT with the e^{+i} sign (an unscaled inverse transform).
void inverseFft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2 * pi / static_cast<double> (len);
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
} // namespace

int PeriodicWave::tableSizeFor (double sampleRate) noexcept
{
    if (sampleRate <= 24000) return 2048;
    if (sampleRate <= 88200) return 4096;
    return 16384;
}

int PeriodicWave::partialsInRange (int range) const noexcept
{
    // Each range culls a third of an octave of partials.
    const double cull = std::pow (2.0, -(range * centsPerRange) / 1200.0);
    return static_cast<int> (cull * (size / 2));
}

std::shared_ptr<const PeriodicWave> PeriodicWave::create (const float* real, const float* imag, int numCoefficients,
                                                          double sampleRate, bool disableNormalization)
{
    std::shared_ptr<PeriodicWave> w (new PeriodicWave());
    w->sampleRate = sampleRate;
    w->size = tableSizeFor (sampleRate);
    const int half = w->size / 2;
    w->lowestFundamental = (sampleRate / 2) / half;
    const int ranges = static_cast<int> (0.5 + 3 * std::log2 (static_cast<double> (w->size)));
    const int components = std::min (numCoefficients, half);

    double scale = 1.0;
    w->tables.resize (static_cast<size_t> (ranges));
    for (int r = 0; r < ranges; ++r)
    {
        const int partials = w->partialsInRange (r);
        std::vector<std::complex<double>> spectrum (static_cast<size_t> (w->size));
        for (int k = 1; k < std::min (components, partials); ++k)
        {
            const double a = real != nullptr ? real[k] : 0.0, b = imag != nullptr ? imag[k] : 0.0;
            spectrum[static_cast<size_t> (k)] = { a, -b }; // Re((a - ib) e^{i k t}) = a cos + b sin
        }
        inverseFft (spectrum);
        auto& table = w->tables[static_cast<size_t> (r)];
        table.resize (static_cast<size_t> (w->size));
        for (int i = 0; i < w->size; ++i)
            table[static_cast<size_t> (i)] = static_cast<float> (spectrum[static_cast<size_t> (i)].real());

        if (r == 0 && ! disableNormalization)
        {
            float peak = 0.0f;
            for (auto v : table)
                peak = std::max (peak, std::abs (v));
            if (peak > 0)
                scale = 1.0 / peak;
        }
        for (auto& v : table)
            v = static_cast<float> (v * scale);
    }
    return w;
}

std::shared_ptr<const PeriodicWave> PeriodicWave::basic (Basic type, double sampleRate)
{
    static std::mutex lock;
    static std::map<std::pair<int, double>, std::shared_ptr<const PeriodicWave>> cache;
    const std::scoped_lock guard (lock);
    auto& slot = cache[{ static_cast<int> (type), sampleRate }];
    if (slot != nullptr)
        return slot;

    const int half = tableSizeFor (sampleRate) / 2;
    std::vector<float> real (static_cast<size_t> (half), 0.0f), imag (static_cast<size_t> (half), 0.0f);
    for (int n = 1; n < half; ++n)
    {
        const double piFactor = 2.0 / (n * pi);
        double b = 0;
        switch (type)
        {
            case Basic::sine: b = n == 1 ? 1.0 : 0.0; break;
            case Basic::square: b = (n & 1) ? 2 * piFactor : 0.0; break;
            case Basic::sawtooth: b = piFactor * ((n & 1) ? 1.0 : -1.0); break;
            case Basic::triangle: b = (n & 1) ? 8.0 / (pi * pi * n * n) * ((n & 3) == 1 ? 1.0 : -1.0) : 0.0; break;
        }
        imag[static_cast<size_t> (n)] = static_cast<float> (b);
    }
    slot = create (real.data(), imag.data(), half, sampleRate, false);
    return slot;
}

void PeriodicWave::tablesFor (double fundamentalHz, const float*& fuller, const float*& sparser, float& mix) const noexcept
{
    const double f = std::abs (fundamentalHz);
    const double ratio = f > 0 ? f / lowestFundamental : 0.5;
    const double centsAbove = std::log2 (ratio) * 1200.0;
    // Chromium starts one range up, so the mix never uses more partials than are safe.
    double range = 1.0 + centsAbove / centsPerRange;
    const int last = numRanges() - 1;
    range = std::clamp (range, 0.0, static_cast<double> (last));
    const int r1 = static_cast<int> (range);
    const int r2 = r1 < last ? r1 + 1 : r1;
    fuller = tables[static_cast<size_t> (r1)].data();
    sparser = tables[static_cast<size_t> (r2)].data();
    mix = static_cast<float> (range - r1);
}

Oscillator::Oscillator() noexcept
    : frequency (440.0f), detune (0.0f)
{
}

void Oscillator::prepare (double sampleRate, double startAt) noexcept
{
    sr = sampleRate;
    const auto nyquist = static_cast<float> (sampleRate / 2);
    frequency = AutomatedParam (frequency.getValue(), -nyquist, nyquist);
    frequency.prepare (sampleRate, startAt);
    detune.prepare (sampleRate, startAt);
    timeOrigin = startAt;
    samplesDone = 0;
    now = startAt;
    phase = 0.0;
}

void Oscillator::process (float* out, int n, const float* frequencyInput, const float* detuneInput) noexcept
{
    float fq[quantum], dq[quantum];
    for (int offset = 0; offset < n; offset += quantum)
    {
        const int m = std::min (quantum, n - offset);
        frequency.process (fq, m, frequencyInput != nullptr ? frequencyInput + offset : nullptr);
        detune.process (dq, m, detuneInput != nullptr ? detuneInput + offset : nullptr);

        // Chromium quirk: in the quantum where the oscillator starts (at frame `startFrame`),
        // it reads the parameter values from the quantum's first frame on, not from its own
        // start, so an event at the start time takes effect min(start, 128 - start) frames late.
        int startFrame = -1;
        for (int i = 0; i < m; ++i)
        {
            const double t = timeOrigin + static_cast<double> (samplesDone + offset + i) / sr;
            if (t >= startTime)
            {
                const double prev = timeOrigin + static_cast<double> (samplesDone + offset + i - 1) / sr;
                if (i > 0 && prev < startTime)
                    startFrame = i;
                break;
            }
        }

        for (int i = 0; i < m; ++i)
        {
            const double t = timeOrigin + static_cast<double> (samplesDone + offset + i) / sr;
            float& y = out[offset + i];
            if (t < startTime || t >= stopTime || wave == nullptr)
            {
                y = 0.0f;
                continue;
            }
            const int k = startFrame > 0 ? i - startFrame : i;
            const double hz = std::clamp (fq[k] * std::pow (2.0, dq[k] / 1200.0), -sr / 2, sr / 2);
            const float* a = nullptr;
            const float* b = nullptr;
            float mix = 0.0f;
            wave->tablesFor (hz, a, b, mix);

            const int size = wave->tableSize();
            const int i0 = static_cast<int> (phase);
            const int i1 = i0 + 1 < size ? i0 + 1 : 0;
            const auto frac = static_cast<float> (phase - i0);
            const float va = a[i0] + (a[i1] - a[i0]) * frac;
            const float vb = b[i0] + (b[i1] - b[i0]) * frac;
            y = va + (vb - va) * mix;

            phase += hz * size / sr;
            phase -= std::floor (phase / size) * size; // also wraps negative frequencies
            if (phase >= size)
                phase = 0.0; // rounding
        }
    }
    samplesDone += n;
    now = timeOrigin + static_cast<double> (samplesDone) / sr;
}
} // namespace bb::dsp
