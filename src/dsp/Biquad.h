#pragma once

#include "dsp/AutomatedParam.h"

namespace bb::dsp
{
// Web Audio's render quantum: primitives work in pieces of this many samples, so
// per-block (k-rate) decisions fall where a browser makes them.
constexpr int quantum = 128;

// A Web Audio BiquadFilterNode: the spec's Audio EQ Cookbook formulas (Q in dB for
// lowpass and highpass, shelves with slope 1) and Chromium's edge cases at 0 Hz, at
// Nyquist and at Q = 0. Coefficients are recomputed per sample while a parameter moves
// and once per quantum otherwise. Up to two channels; double-precision state.
class Biquad
{
public:
    enum class Type { lowpass, highpass, bandpass, lowshelf, highshelf, peaking, notch, allpass };

    struct Coefficients
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; // normalised by a0
    };

    static constexpr int maxChannels = 2;

    Biquad() noexcept;

    void prepare (double sampleRate, double startTime = 0.0) noexcept;
    void reset() noexcept; // clears the filter memory

    void setType (Type t) noexcept { type = t; }
    Type getType() const noexcept { return type; }

    AutomatedParam frequency; // Hz, default 350, [0, Nyquist]
    AutomatedParam Q;         // default 1
    AutomatedParam gain;      // dB, default 0 (shelves and peaking)
    AutomatedParam detune;    // cents, default 0

    // In place is allowed (in == out). frequencyInput (may be null) is an audio-rate input added
    // to the frequency parameter, as an LFO connected to it in Web Audio.
    void process (const float* const* in, float* const* out, int numChannels, int numSamples, const float* frequencyInput = nullptr) noexcept;

    // The spec's coefficients for the given values (frequency in Hz).
    static Coefficients coefficients (Type type, double sampleRate, double frequencyHz, double q, double gainDb, double detuneCents) noexcept;

    // |H| at a frequency, from coefficients (for tests and the EQ display).
    static double magnitude (const Coefficients& c, double sampleRate, double frequencyHz) noexcept;

private:
    void processQuantum (const float* const* in, float* const* out, int numChannels, int offset, int n, const float* frequencyInput) noexcept;

    Type type = Type::lowpass;
    double sr = 48000.0;
    double x1[maxChannels] {}, x2[maxChannels] {}, y1[maxChannels] {}, y2[maxChannels] {};
};
} // namespace bb::dsp
