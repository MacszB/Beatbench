#pragma once

#include <complex>
#include <vector>

namespace bb::dsp
{
// Radix-2 complex FFT with precomputed twiddles (sizes are powers of two).
class Fft
{
public:
    explicit Fft (int size = 256);
    int size() const noexcept { return n; }
    void forward (std::complex<double>* data) const noexcept; // e^{-i}
    void inverse (std::complex<double>* data) const noexcept; // e^{+i}, scaled by 1/n

private:
    void transform (std::complex<double>* data, bool inverse) const noexcept;
    int n;
    std::vector<int> bitReverse;
    std::vector<std::complex<double>> twiddles;
};

// Web Audio ConvolverNode: the impulse response is normalised as Chromium does it
// (-58 dB calibration, scaled by 44.1 kHz / its sample rate, from the RMS power) unless
// `normalize` is false; mono or stereo IRs, a stereo IR convolving each channel with its
// own response. Zero latency: the response's first 2 x 2048 frames convolve in 128-frame blocks; the rest
// (a reverb's long tail) in 2048-frame blocks, each one's work spread over the 16 blocks it has before it is
// heard. About a tenth of the work of 128-frame blocks throughout, the same result.
class Convolver
{
public:
    static constexpr int blockSize = 128, tailBlock = 2048, slices = tailBlock / blockSize;

    // Off the audio thread. channels: 1 or 2 responses of equal length.
    void setImpulseResponse (const std::vector<std::vector<float>>& channels, double irSampleRate, bool normalize = true);
    static float normalizationScale (const std::vector<std::vector<float>>& channels, double irSampleRate) noexcept;

    void reset() noexcept;
    // Up to two channels (a mono IR serves both). Whole 128-frame blocks have zero latency;
    // other sizes go through a FIFO with one block of latency.
    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;

private:
    void processBlock (int numChannels) noexcept;
    void tailStep (int numChannels) noexcept;

    Fft fft { 2 * blockSize };
    int partitions = 0;
    std::vector<std::vector<std::vector<std::complex<double>>>> irSpectra; // [channel][partition][bin]
    struct Channel
    {
        std::vector<std::vector<std::complex<double>>> history; // past input spectra, ring
        std::vector<float> previousBlock, inputBlock, outputBlock;
        std::vector<std::complex<double>> scratch, accumulator;
    };
    std::vector<Channel> state;
    int historyHead = 0, fill = 0;

    // the tail: response frames from 2 * tailBlock on, in tailBlock partitions (half spectra: bins 0..tailBlock)
    Fft tailFft { 2 * tailBlock };
    int tailParts = 0;
    std::vector<std::vector<std::vector<std::complex<double>>>> tailIr; // [channel][partition][bin]
    struct TailChannel
    {
        std::vector<std::vector<std::complex<double>>> history; // past input spectra (half), ring
        std::vector<float> previous, current, out, next;      // out: heard now; next: being made
        std::vector<std::complex<double>> work, acc;
    };
    std::vector<TailChannel> tail;
    int tailHead = 0, tailPos = 0, tailSlice = -1; // tailSlice: the job's next step (-1: none)
};
} // namespace bb::dsp
