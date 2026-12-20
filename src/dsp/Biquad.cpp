#include "dsp/Biquad.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;

Biquad::Coefficients normalise (double b0, double b1, double b2, double a0, double a1, double a2) noexcept
{
    const double k = 1.0 / a0;
    return { b0 * k, b1 * k, b2 * k, a1 * k, a2 * k };
}

Biquad::Coefficients gainOnly (double g) noexcept { return { g, 0, 0, 0, 0 }; }

// Denormals: flush tiny filter memory to zero (silence after a note must stay cheap).
inline double flush (double v) noexcept { return std::abs (v) < 1e-30 ? 0.0 : v; }
} // namespace

Biquad::Biquad() noexcept
    : frequency (350.0f, 0.0f, 24000.0f), Q (1.0f), gain (0.0f), detune (0.0f)
{
}

void Biquad::prepare (double sampleRate, double startTime) noexcept
{
    sr = sampleRate;
    const auto nyquist = static_cast<float> (sampleRate / 2);
    frequency = AutomatedParam (frequency.getValue(), 0.0f, nyquist);
    for (auto* p : { &frequency, &Q, &gain, &detune })
        p->prepare (sampleRate, startTime);
    reset();
}

void Biquad::reset() noexcept
{
    for (int c = 0; c < maxChannels; ++c)
        x1[c] = x2[c] = y1[c] = y2[c] = 0.0;
}

Biquad::Coefficients Biquad::coefficients (Type type, double sampleRate, double frequencyHz, double q, double gainDb, double detuneCents) noexcept
{
    const double nyquist = sampleRate / 2;
    // Chromium: normalised frequency f0 / Nyquist, clamped to [0, 1]
    const double f = std::clamp (frequencyHz * std::pow (2.0, detuneCents / 1200.0) / nyquist, 0.0, 1.0);
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = pi * f;
    const double cw = std::cos (w0), sw = std::sin (w0);

    switch (type)
    {
        case Type::lowpass:
        {
            if (f >= 1.0) return gainOnly (1.0);
            if (f <= 0.0) return gainOnly (0.0);
            const double alpha = sw / (2.0 * std::pow (10.0, q / 20.0));
            return normalise ((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
        }
        case Type::highpass:
        {
            if (f >= 1.0) return gainOnly (0.0);
            if (f <= 0.0) return gainOnly (1.0);
            const double alpha = sw / (2.0 * std::pow (10.0, q / 20.0));
            return normalise ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
        }
        case Type::bandpass:
        {
            if (f <= 0.0 || f >= 1.0) return gainOnly (0.0);
            if (q <= 0.0) return gainOnly (1.0);
            const double alpha = sw / (2.0 * q);
            return normalise (alpha, 0, -alpha, 1 + alpha, -2 * cw, 1 - alpha);
        }
        case Type::notch:
        {
            if (f <= 0.0 || f >= 1.0) return gainOnly (1.0);
            if (q <= 0.0) return gainOnly (0.0);
            const double alpha = sw / (2.0 * q);
            return normalise (1, -2 * cw, 1, 1 + alpha, -2 * cw, 1 - alpha);
        }
        case Type::allpass:
        {
            if (f <= 0.0 || f >= 1.0) return gainOnly (1.0);
            if (q <= 0.0) return gainOnly (-1.0);
            const double alpha = sw / (2.0 * q);
            return normalise (1 - alpha, -2 * cw, 1 + alpha, 1 + alpha, -2 * cw, 1 - alpha);
        }
        case Type::peaking:
        {
            if (f <= 0.0 || f >= 1.0) return gainOnly (1.0);
            if (q <= 0.0) return gainOnly (A * A);
            const double alpha = sw / (2.0 * q);
            return normalise (1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
        }
        case Type::lowshelf:
        {
            if (f >= 1.0) return gainOnly (A * A);
            if (f <= 0.0) return gainOnly (1.0);
            const double alpha = sw / 2 * std::sqrt (2.0); // slope S = 1
            const double k = 2 * std::sqrt (A) * alpha;
            return normalise (A * ((A + 1) - (A - 1) * cw + k), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - k),
                              (A + 1) + (A - 1) * cw + k, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - k);
        }
        case Type::highshelf:
        {
            if (f >= 1.0) return gainOnly (1.0);
            if (f <= 0.0) return gainOnly (A * A);
            const double alpha = sw / 2 * std::sqrt (2.0);
            const double k = 2 * std::sqrt (A) * alpha;
            return normalise (A * ((A + 1) + (A - 1) * cw + k), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - k),
                              (A + 1) - (A - 1) * cw + k, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - k);
        }
    }
    return gainOnly (1.0);
}

double Biquad::magnitude (const Coefficients& c, double sampleRate, double frequencyHz) noexcept
{
    const double w = 2 * pi * frequencyHz / sampleRate;
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
    return std::abs ((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2));
}

void Biquad::process (const float* const* in, float* const* out, int numChannels, int numSamples, const float* frequencyInput) noexcept
{
    numChannels = std::min (numChannels, maxChannels);
    for (int offset = 0; offset < numSamples; offset += quantum)
        processQuantum (in, out, numChannels, offset, std::min (quantum, numSamples - offset), frequencyInput != nullptr ? frequencyInput + offset : nullptr);
}

void Biquad::processQuantum (const float* const* in, float* const* out, int numChannels, int offset, int n, const float* frequencyInput) noexcept
{
    float fq[quantum], qq[quantum], gq[quantum], dq[quantum];
    bool still = frequency.process (fq, n, frequencyInput);
    still = Q.process (qq, n) && still;
    still = gain.process (gq, n) && still;
    still = detune.process (dq, n) && still;

    Coefficients c = coefficients (type, sr, fq[0], qq[0], gq[0], dq[0]);
    for (int i = 0; i < n; ++i)
    {
        if (! still && i > 0)
            c = coefficients (type, sr, fq[i], qq[i], gq[i], dq[i]);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double x = in[ch][offset + i];
            const double y = c.b0 * x + c.b1 * x1[ch] + c.b2 * x2[ch] - c.a1 * y1[ch] - c.a2 * y2[ch];
            x2[ch] = x1[ch];
            x1[ch] = x;
            y2[ch] = y1[ch];
            y1[ch] = flush (y);
            out[ch][offset + i] = static_cast<float> (y);
        }
    }
}
} // namespace bb::dsp
