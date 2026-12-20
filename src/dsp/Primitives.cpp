#include "dsp/Primitives.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double twoPi = 2 * pi;

// Blackman window with alpha 0.16, as Chromium's resamplers use.
constexpr double a0 = 0.5 * (1 - 0.16), a1 = 0.5, a2 = 0.5 * 0.16;
} // namespace

// ---------------------------------------------------------------------------
void Gain::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    float g[quantum];
    for (int offset = 0; offset < numSamples; offset += quantum)
    {
        const int n = std::min (quantum, numSamples - offset);
        gain.process (g, n);
        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = 0; i < n; ++i)
                out[ch][offset + i] = in[ch][offset + i] * g[i];
    }
}

// ---------------------------------------------------------------------------
void StereoPanner::process (const float* const* in, int numInputChannels, float* const* out, int numSamples) noexcept
{
    float p[quantum];
    for (int offset = 0; offset < numSamples; offset += quantum)
    {
        const int n = std::min (quantum, numSamples - offset);
        pan.process (p, n);
        for (int i = 0; i < n; ++i)
        {
            const int k = offset + i;
            const double v = p[i];
            if (numInputChannels < 2)
            {
                const double x = (v + 1) / 2;
                const float s = in[0][k];
                out[0][k] = static_cast<float> (s * std::cos (x * pi / 2));
                out[1][k] = static_cast<float> (s * std::sin (x * pi / 2));
            }
            else
            {
                const float l = in[0][k], r = in[1][k];
                const double x = v <= 0 ? v + 1 : v;
                const double gl = std::cos (x * pi / 2), gr = std::sin (x * pi / 2);
                if (v <= 0)
                {
                    out[0][k] = static_cast<float> (l + r * gl);
                    out[1][k] = static_cast<float> (r * gr);
                }
                else
                {
                    out[0][k] = static_cast<float> (l * gl);
                    out[1][k] = static_cast<float> (r + l * gr);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
void Delay::prepare (double sampleRate, int numChannels, double startTime)
{
    sr = sampleRate;
    size = static_cast<int> (std::ceil (maxDelay * sampleRate)) + quantum + 2;
    lines.assign (static_cast<size_t> (std::max (1, numChannels)), std::vector<float> (static_cast<size_t> (size), 0.0f));
    writeIndex = 0;
    delayTime.prepare (sampleRate, startTime);
}

void Delay::reset() noexcept
{
    for (auto& l : lines)
        std::fill (l.begin(), l.end(), 0.0f);
}

void Delay::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, static_cast<int> (lines.size()));
    float d[quantum];
    for (int offset = 0; offset < numSamples; offset += quantum)
    {
        const int n = std::min (quantum, numSamples - offset);
        delayTime.process (d, n);
        for (int i = 0; i < n; ++i)
        {
            const double delaySamples = std::clamp (static_cast<double> (d[i]), minDelay, maxDelay) * sr;
            double readPos = writeIndex - delaySamples;
            if (readPos < 0)
                readPos += size;
            const int r0 = static_cast<int> (readPos);
            const int r1 = r0 + 1 < size ? r0 + 1 : 0;
            const auto frac = static_cast<float> (readPos - r0);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto& line = lines[static_cast<size_t> (ch)];
                line[static_cast<size_t> (writeIndex)] = in[ch][offset + i];
                const float a = line[static_cast<size_t> (r0)], b = line[static_cast<size_t> (r1)];
                out[ch][offset + i] = a + (b - a) * frac;
            }
            if (++writeIndex == size)
                writeIndex = 0;
        }
    }
}

void Delay::read (float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, static_cast<int> (lines.size()));
    float d[2][quantum];
    for (int offset = 0; offset < numSamples; offset += quantum)
    {
        const int n = std::min (quantum, numSamples - offset);
        // one delay time for every channel (Chromium reads its automation once per channel,
        // gliding twice as fast with stereo: a defect, not reproduced)
        delayTime.process (d[0], n);
        std::copy (d[0], d[0] + n, d[1]);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto& line = lines[static_cast<size_t> (ch)];
            const float* dt = d[std::min (ch, 1)];
            for (int i = 0; i < n; ++i)
            {
                // sample i of this block is written later, at writeIndex + i
                const double delaySamples = std::clamp (static_cast<double> (dt[i]), minDelay, maxDelay) * sr;
                double readPos = writeIndex + offset + i - delaySamples;
                while (readPos < 0)
                    readPos += size;
                while (readPos >= size)
                    readPos -= size;
                const int r0 = static_cast<int> (readPos);
                const int r1 = r0 + 1 < size ? r0 + 1 : 0;
                const auto frac = static_cast<float> (readPos - r0);
                const float a = line[static_cast<size_t> (r0)], b = line[static_cast<size_t> (r1)];
                out[ch][offset + i] = a + (b - a) * frac;
            }
        }
    }
}

void Delay::write (const float* const* in, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, static_cast<int> (lines.size()));
    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            lines[static_cast<size_t> (ch)][static_cast<size_t> (writeIndex)] = in[ch][i];
        if (++writeIndex == size)
            writeIndex = 0;
    }
}

// ---------------------------------------------------------------------------
UpSampler2x::UpSampler2x() noexcept
{
    // A sinc centred half a sample between inputs, windowed (Chromium's UpSampler).
    const int half = kernelSize / 2;
    const double offset = -0.5;
    for (int i = 0; i < kernelSize; ++i)
    {
        const double s = pi * (i - half - offset);
        const double sinc = s == 0 ? 1.0 : std::sin (s) / s;
        const double x = (i - offset) / kernelSize;
        kernel[static_cast<size_t> (i)] = sinc * (a0 - a1 * std::cos (twoPi * x) + a2 * std::cos (twoPi * 2 * x));
    }
}

void UpSampler2x::reset() noexcept { history.fill (0.0f); }

void UpSampler2x::process (const float* in, float* out, int n) noexcept
{
    // history holds the last kernelSize inputs; newest last.
    const int half = kernelSize / 2;
    for (int i = 0; i < n; ++i)
    {
        std::move (history.begin() + 1, history.begin() + kernelSize, history.begin());
        history[static_cast<size_t> (kernelSize - 1)] = in[i];
        // even: the input delayed by half the kernel; odd: the interpolated point after it
        out[2 * i] = history[static_cast<size_t> (kernelSize - 1 - half)];
        double sum = 0;
        for (int k = 0; k < kernelSize; ++k)
            sum += kernel[static_cast<size_t> (k)] * history[static_cast<size_t> (kernelSize - 1 - k)];
        out[2 * i + 1] = static_cast<float> (sum);
    }
}

DownSampler2x::DownSampler2x() noexcept
{
    // Half-band low-pass: even taps are zero except the centre (0.5), so only odd taps are kept.
    const int half = kernelSize / 2;
    const double scale = 0.5;
    for (int i = 1; i < kernelSize; i += 2)
    {
        const double s = scale * pi * (i - half);
        const double sinc = (s == 0 ? 1.0 : std::sin (s) / s) * scale;
        const double x = static_cast<double> (i) / kernelSize;
        reducedKernel[static_cast<size_t> ((i - 1) / 2)] = sinc * (a0 - a1 * std::cos (twoPi * x) + a2 * std::cos (twoPi * 2 * x));
    }
}

void DownSampler2x::reset() noexcept { history.fill (0.0f); }

void DownSampler2x::process (const float* in, float* out, int n) noexcept
{
    const int half = kernelSize / 2;
    for (int i = 0; i < n; ++i)
    {
        // history[0 .. kernelSize + 1]: x2[2i] sits at index kernelSize, x2[2i + 1] after it.
        std::move (history.begin() + 2, history.begin() + kernelSize + 2, history.begin());
        history[static_cast<size_t> (kernelSize)] = in[2 * i];
        history[static_cast<size_t> (kernelSize + 1)] = in[2 * i + 1];
        // Centred on the even (base-rate) sample: y[i] = sum over odd taps j of h[j] * x2[2i - j]
        // plus 0.5 * x2[2i - half], a delay of exactly half/2 base-rate frames.
        const int even = kernelSize;
        double sum = 0;
        for (int m = 0; m < kernelSize / 2; ++m)
            sum += reducedKernel[static_cast<size_t> (m)] * history[static_cast<size_t> (even - (2 * m + 1))];
        sum += 0.5 * history[static_cast<size_t> (even - half)];
        out[i] = static_cast<float> (sum);
    }
}

// ---------------------------------------------------------------------------
float WaveShaper::shape (const float* c, int length, float x) noexcept
{
    if (length <= 0)
        return x;
    const double v = (length - 1) * 0.5 * (static_cast<double> (x) + 1.0);
    if (v <= 0)
        return c[0];
    if (v >= length - 1)
        return c[length - 1];
    const int k = static_cast<int> (v);
    const double f = v - k;
    return static_cast<float> ((1 - f) * c[k] + f * c[k + 1]);
}

void WaveShaper::setCurve (const float* data, int length)
{
    curve.assign (data, data + std::max (0, length));
}

void WaveShaper::reset() noexcept
{
    for (auto& s : state)
    {
        s.up1.reset();
        s.up2.reset();
        s.down1.reset();
        s.down2.reset();
    }
}

void WaveShaper::shapeInPlace (float* data, int n) const noexcept
{
    const int len = static_cast<int> (curve.size());
    if (len == 0)
        return; // no curve: the input passes unchanged (spec)
    for (int i = 0; i < n; ++i)
        data[i] = shape (curve.data(), len, data[i]);
}

void WaveShaper::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, maxChannels);
    if (curve.empty())
    {
        // No curve: Chromium copies the input, without the oversampling delay.
        for (int ch = 0; ch < numChannels; ++ch)
            if (in[ch] != out[ch])
                std::copy (in[ch], in[ch] + numSamples, out[ch]);
        return;
    }
    float x2[quantum * 2], x4[quantum * 4];
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& s = state[static_cast<size_t> (ch)];
        for (int offset = 0; offset < numSamples; offset += quantum)
        {
            const int n = std::min (quantum, numSamples - offset);
            const float* src = in[ch] + offset;
            float* dst = out[ch] + offset;
            switch (oversample)
            {
                case Oversample::none:
                    std::copy (src, src + n, dst);
                    shapeInPlace (dst, n);
                    break;
                case Oversample::x2:
                    s.up1.process (src, x2, n);
                    shapeInPlace (x2, 2 * n);
                    s.down1.process (x2, dst, n);
                    break;
                case Oversample::x4:
                    s.up1.process (src, x2, n);
                    s.up2.process (x2, x4, 2 * n);
                    shapeInPlace (x4, 4 * n);
                    s.down2.process (x4, x2, 2 * n);
                    s.down1.process (x2, dst, n);
                    break;
            }
        }
    }
}
} // namespace bb::dsp
