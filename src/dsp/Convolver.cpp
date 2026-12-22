#include "dsp/Convolver.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
}

Fft::Fft (int size) : n (size), bitReverse (static_cast<size_t> (size)), twiddles (static_cast<size_t> (size / 2))
{
    int bits = 0;
    while ((1 << bits) < n)
        ++bits;
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        bitReverse[static_cast<size_t> (i)] = r;
    }
    for (int k = 0; k < n / 2; ++k)
        twiddles[static_cast<size_t> (k)] = std::polar (1.0, -2 * pi * k / n);
}

void Fft::transform (std::complex<double>* a, bool inv) const noexcept
{
    for (int i = 0; i < n; ++i)
        if (const int j = bitReverse[static_cast<size_t> (i)]; i < j)
            std::swap (a[i], a[j]);
    for (int len = 2; len <= n; len <<= 1)
    {
        const int step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; ++k)
            {
                auto w = twiddles[static_cast<size_t> (k * step)];
                if (inv)
                    w = std::conj (w);
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
}

void Fft::forward (std::complex<double>* data) const noexcept { transform (data, false); }

void Fft::inverse (std::complex<double>* data) const noexcept
{
    transform (data, true);
    const double scale = 1.0 / n;
    for (int i = 0; i < n; ++i)
        data[i] *= scale;
}

float Convolver::normalizationScale (const std::vector<std::vector<float>>& channels, double irSampleRate) noexcept
{
    // Chromium's Reverb::CalculateNormalizationScale
    constexpr float gainCalibrationDb = -58;
    constexpr float gainCalibrationSampleRate = 44100;
    constexpr float minPower = 0.000125f;
    double sum = 0;
    size_t length = 0;
    for (const auto& ch : channels)
    {
        length = ch.size();
        for (auto v : ch)
            sum += static_cast<double> (v) * v;
    }
    const auto count = static_cast<double> (channels.size() * length);
    float power = count > 0 ? static_cast<float> (std::sqrt (sum / count)) : 0.0f;
    power = std::max (power, minPower);
    float scale = 1 / power;
    scale *= std::pow (10.0f, gainCalibrationDb * 0.05f);
    if (irSampleRate > 0)
        scale *= gainCalibrationSampleRate / static_cast<float> (irSampleRate);
    if (channels.size() == 4)
        scale *= 0.5f; // true stereo
    return scale;
}

void Convolver::setImpulseResponse (const std::vector<std::vector<float>>& channels, double irSampleRate, bool normalize)
{
    const float scale = normalize ? normalizationScale (channels, irSampleRate) : 1.0f;
    const size_t length = channels.empty() ? 0 : channels[0].size();
    partitions = static_cast<int> ((length + blockSize - 1) / blockSize);
    const int bins = 2 * blockSize;

    irSpectra.assign (channels.size(), {});
    for (size_t c = 0; c < channels.size(); ++c)
    {
        auto& parts = irSpectra[c];
        parts.assign (static_cast<size_t> (partitions), std::vector<std::complex<double>> (static_cast<size_t> (bins)));
        for (int p = 0; p < partitions; ++p)
        {
            auto& spec = parts[static_cast<size_t> (p)];
            for (int i = 0; i < blockSize; ++i)
            {
                const size_t k = static_cast<size_t> (p * blockSize + i);
                spec[static_cast<size_t> (i)] = k < channels[c].size() ? channels[c][k] * scale : 0.0f;
            }
            fft.forward (spec.data());
        }
    }

    state.assign (2, {});
    for (auto& s : state)
    {
        s.history.assign (static_cast<size_t> (std::max (1, partitions)), std::vector<std::complex<double>> (static_cast<size_t> (bins)));
        s.previousBlock.assign (blockSize, 0.0f);
        s.inputBlock.assign (blockSize, 0.0f);
        s.outputBlock.assign (blockSize, 0.0f);
        s.scratch.assign (static_cast<size_t> (bins), {});
        s.accumulator.assign (static_cast<size_t> (bins), {});
    }
    reset();
}

void Convolver::reset() noexcept
{
    for (auto& s : state)
    {
        for (auto& h : s.history)
            std::fill (h.begin(), h.end(), std::complex<double> {});
        std::fill (s.previousBlock.begin(), s.previousBlock.end(), 0.0f);
        std::fill (s.inputBlock.begin(), s.inputBlock.end(), 0.0f);
        std::fill (s.outputBlock.begin(), s.outputBlock.end(), 0.0f);
    }
    historyHead = 0;
    fill = 0;
}

// Uniform partitioned overlap-save: FFT [previous block | this block], multiply with each
// IR partition's spectrum against the matching past input, keep the second half.
void Convolver::processBlock (int numChannels) noexcept
{
    const int bins = 2 * blockSize;
    historyHead = (historyHead + partitions - 1) % partitions;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto& s = state[static_cast<size_t> (ch)];
        auto& spectrum = s.history[static_cast<size_t> (historyHead)];
        for (int i = 0; i < blockSize; ++i)
        {
            spectrum[static_cast<size_t> (i)] = s.previousBlock[static_cast<size_t> (i)];
            spectrum[static_cast<size_t> (i + blockSize)] = s.inputBlock[static_cast<size_t> (i)];
        }
        fft.forward (spectrum.data());
        s.previousBlock = s.inputBlock;

        const auto& ir = irSpectra[std::min (static_cast<size_t> (ch), irSpectra.size() - 1)];
        // The input and the response are real, so their spectra are mirror images around the middle
        // (X[N - k] = conj X[k]): only bins 0..N/2 are multiplied and summed, the rest mirrored after. Half
        // the work of the full product, the same result; plain doubles so the loop vectorises.
        std::fill (s.accumulator.begin(), s.accumulator.end(), std::complex<double> {});
        auto* acc = reinterpret_cast<double*> (s.accumulator.data());
        const int half = blockSize; // bins 0..N/2 (N = 2 * blockSize)
        for (int p = 0; p < partitions; ++p)
        {
            const auto* x = reinterpret_cast<const double*> (s.history[static_cast<size_t> ((historyHead + p) % partitions)].data());
            const auto* h = reinterpret_cast<const double*> (ir[static_cast<size_t> (p)].data());
            for (int k = 0; k <= half; ++k)
            {
                const double xr = x[2 * k], xi = x[2 * k + 1], hr = h[2 * k], hi = h[2 * k + 1];
                acc[2 * k] += xr * hr - xi * hi;
                acc[2 * k + 1] += xr * hi + xi * hr;
            }
        }
        for (int k = 1; k < half; ++k)
            s.accumulator[static_cast<size_t> (bins - k)] = std::conj (s.accumulator[static_cast<size_t> (k)]);
        fft.inverse (s.accumulator.data());
        for (int i = 0; i < blockSize; ++i)
            s.outputBlock[static_cast<size_t> (i)] = static_cast<float> (s.accumulator[static_cast<size_t> (i + blockSize)].real());
    }
}

void Convolver::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, 2);
    if (partitions == 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            std::fill (out[ch], out[ch] + numSamples, 0.0f);
        return;
    }

    // Whole 128-frame blocks (the engine's quantum): zero latency.
    if (fill == 0 && numSamples % blockSize == 0)
    {
        for (int offset = 0; offset < numSamples; offset += blockSize)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                std::copy (in[ch] + offset, in[ch] + offset + blockSize, state[static_cast<size_t> (ch)].inputBlock.begin());
            processBlock (numChannels);
            for (int ch = 0; ch < numChannels; ++ch)
                std::copy (state[static_cast<size_t> (ch)].outputBlock.begin(), state[static_cast<size_t> (ch)].outputBlock.end(), out[ch] + offset);
        }
        return;
    }

    // Any other size: a FIFO, one block of latency.
    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& s = state[static_cast<size_t> (ch)];
            const float x = in[ch][i];
            out[ch][i] = s.outputBlock[static_cast<size_t> (fill)];
            s.inputBlock[static_cast<size_t> (fill)] = x;
        }
        if (++fill == blockSize)
        {
            processBlock (numChannels);
            fill = 0;
        }
    }
}
} // namespace bb::dsp