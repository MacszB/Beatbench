#pragma once

#include "dsp/AutomatedParam.h"
#include "dsp/Biquad.h"

#include <array>
#include <vector>

namespace bb::dsp
{
// Web Audio GainNode: out = in * gain (a-rate).
class Gain
{
public:
    Gain() noexcept : gain (1.0f) {}
    void prepare (double sampleRate, double startTime = 0.0) noexcept { gain.prepare (sampleRate, startTime); }
    AutomatedParam gain;
    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;
};

// Web Audio StereoPannerNode: equal-power panning, the spec's mono and stereo rules.
class StereoPanner
{
public:
    StereoPanner() noexcept : pan (0.0f, -1.0f, 1.0f) {}
    void prepare (double sampleRate, double startTime = 0.0) noexcept { pan.prepare (sampleRate, startTime); }
    AutomatedParam pan;
    // numInputChannels 1 (mono) or 2; output is always stereo. In place allowed for stereo.
    void process (const float* const* in, int numInputChannels, float* const* out, int numSamples) noexcept;
};

// Web Audio DelayNode: delayTime (a-rate) up to maxDelay seconds, linear interpolation
// between samples. In a feedback loop the spec's minimum is one quantum: set it with
// setMinimumDelay (quantum / sampleRate). Memory is allocated in prepare only.
class Delay
{
public:
    explicit Delay (double maxDelaySeconds = 1.0) noexcept : delayTime (0.0f, 0.0f, static_cast<float> (maxDelaySeconds)), maxDelay (maxDelaySeconds) {}
    void prepare (double sampleRate, int numChannels = 2, double startTime = 0.0);
    void reset() noexcept;
    void setMinimumDelay (double seconds) noexcept { minDelay = seconds; }
    AutomatedParam delayTime;
    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;

    // For a feedback loop (the delay must be at least numSamples): read this block's output,
    // then write its input (the loop's sum). Web Audio runs cycles the same way.
    void read (float* const* out, int numChannels, int numSamples) noexcept;
    void write (const float* const* in, int numChannels, int numSamples) noexcept;

private:
    double maxDelay, minDelay = 0.0, sr = 48000.0;
    std::vector<std::vector<float>> lines;
    int writeIndex = 0, size = 0;
};

// Chromium's 2x half-band resamplers (Blackman-windowed sinc; the up-sampler's kernel is
// 128 taps, the down-sampler's 256), used by WaveShaper oversampling.
class UpSampler2x
{
public:
    static constexpr int kernelSize = 128;
    UpSampler2x() noexcept;
    void reset() noexcept;
    void process (const float* in, float* out2x, int numInputSamples) noexcept; // out holds 2n
    static constexpr int latencyFrames() noexcept { return kernelSize / 2; } // input frames

private:
    std::array<double, kernelSize> kernel {};
    std::array<float, kernelSize * 2> history {}; // last inputs, newest at the end
};

class DownSampler2x
{
public:
    static constexpr int kernelSize = 256;
    DownSampler2x() noexcept;
    void reset() noexcept;
    void process (const float* in2x, float* out, int numOutputSamples) noexcept; // in holds 2n
    static constexpr int latencyFrames() noexcept { return kernelSize / 2; } // input (2x) frames

private:
    std::array<double, kernelSize / 2> reducedKernel {};
    std::array<float, kernelSize * 2> history {};
};

// Web Audio WaveShaperNode: the spec's curve lookup with linear interpolation, and
// 'none' / '2x' / '4x' oversampling as Chromium does it. Without a curve the input
// passes unchanged and undelayed. The curve is copied in
// setCurve (call it off the audio thread or before starting).
class WaveShaper
{
public:
    enum class Oversample { none, x2, x4 };
    static constexpr int maxChannels = 2;

    void setCurve (const float* curve, int length);
    void setOversample (Oversample o) noexcept { oversample = o; }
    void reset() noexcept;
    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;

    // The spec's lookup for one value.
    static float shape (const float* curve, int length, float x) noexcept;

private:
    void shapeInPlace (float* data, int n) const noexcept;

    std::vector<float> curve;
    Oversample oversample = Oversample::none;
    struct ChannelState
    {
        UpSampler2x up1, up2;
        DownSampler2x down1, down2;
    };
    std::array<ChannelState, maxChannels> state;
};
} // namespace bb::dsp
