#pragma once

#include "dsp/AutomatedParam.h"

#include <memory>
#include <vector>

namespace bb::dsp
{
// A Web Audio PeriodicWave as Chromium builds it: band-limited wavetables, three per
// octave, each with fewer partials than the one below, made by an inverse FFT from the
// Fourier coefficients. Unless normalisation is disabled, every table is scaled so the
// fullest one peaks at 1 (the built-in waveforms too). Build off the audio thread.
class PeriodicWave
{
public:
    enum class Basic { sine, square, sawtooth, triangle };

    // real[k], imag[k]: cosine and sine terms of partial k (index 0, DC, is ignored).
    static std::shared_ptr<const PeriodicWave> create (const float* real, const float* imag, int numCoefficients,
                                                       double sampleRate, bool disableNormalization = false);

    // The built-in waveforms (cached per sample rate; the first call builds them).
    static std::shared_ptr<const PeriodicWave> basic (Basic type, double sampleRate);

    // Table size for a sample rate: 2048 up to 24 kHz, 4096 up to 88.2 kHz, else 16384.
    static int tableSizeFor (double sampleRate) noexcept;

    // The two tables to mix for a fundamental, and how much of the second.
    void tablesFor (double fundamentalHz, const float*& fuller, const float*& sparser, float& mix) const noexcept;

    int tableSize() const noexcept { return size; }
    int numRanges() const noexcept { return static_cast<int> (tables.size()); }
    int partialsInRange (int range) const noexcept;

private:
    PeriodicWave() = default;
    int size = 4096;
    double sampleRate = 48000.0, lowestFundamental = 0.0;
    static constexpr double centsPerRange = 1200.0 / 3.0;
    std::vector<std::vector<float>> tables;
};

// A Web Audio OscillatorNode: phase accumulates frequency * 2^(detune/1200) in table
// units, the band-limited tables are chosen per sample from the fundamental, and output
// runs from start() to stop(). Audio-rate inputs (FM, vibrato) add to the parameters.
class Oscillator
{
public:
    Oscillator() noexcept;

    void prepare (double sampleRate, double startTime = 0.0) noexcept;
    void setWave (std::shared_ptr<const PeriodicWave> w) noexcept { wave = std::move (w); }
    void start (double when) noexcept { startTime = when; }
    void stop (double when) noexcept { stopTime = when; }
    bool finished() const noexcept { return now >= stopTime; }

    AutomatedParam frequency; // Hz, default 440, clamped to +-Nyquist
    AutomatedParam detune;    // cents

    // Writes n samples (0 outside start..stop). Modulation arrays may be null.
    void process (float* out, int n, const float* frequencyInput = nullptr, const float* detuneInput = nullptr) noexcept;

private:
    std::shared_ptr<const PeriodicWave> wave;
    double sr = 48000.0, now = 0.0, phase = 0.0;
    bool running = false;
    long long samplesDone = 0;
    double timeOrigin = 0.0;
    double startTime = std::numeric_limits<double>::infinity(), stopTime = std::numeric_limits<double>::infinity();
};
} // namespace bb::dsp
