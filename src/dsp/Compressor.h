#pragma once

#include "dsp/AutomatedParam.h"

#include <array>

namespace bb::dsp
{
// Web Audio DynamicsCompressorNode as Chromium implements it (DynamicsCompressorKernel):
// a knee curve whose k is solved so the slope after the knee is 1/ratio, a 6 ms
// look-ahead (pre-delay), the detector and gain envelope run in 32-frame divisions with
// Chromium's adaptive release polynomial, a sine-warped gain, and makeup gain
// (1 / curve(1))^0.6. Parameters are k-rate (read once per 128-frame quantum). Unlike Chromium,
// the detector starts relaxed (no gain dip at start-up).
class Compressor
{
public:
    static constexpr int maxChannels = 2;
    static constexpr int maxPreDelayFrames = 1024;
    static constexpr int divisionFrames = 32;

    Compressor() noexcept;
    void prepare (double sampleRate, double startTime = 0.0) noexcept;
    void reset() noexcept;

    AutomatedParam threshold; // dB, default -24, [-100, 0]
    AutomatedParam knee;      // dB, default 30, [0, 40]
    AutomatedParam ratio;     // default 12, [1, 20]
    AutomatedParam attack;    // s, default 0.003, [0, 1]
    AutomatedParam release;   // s, default 0.25, [0, 1]

    // Gain reduction in dB (<= 0), as DynamicsCompressorNode.reduction reports it.
    float reduction() const noexcept { return meteringGainDb; }

    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;

    // The static curve, for tests: k for the current threshold/knee/ratio, and the
    // shaped value of x (linear amplitude).
    float curveK() const noexcept { return k; }
    float saturate (float x) const noexcept;
    float slopeAt (float x) const noexcept;
    void setStaticCurve (float thresholdDb, float kneeDb, float ratioValue) noexcept;

private:
    void processQuantum (const float* const* in, float* const* out, int numChannels, int offset, int n) noexcept;
    float kneeCurve (float x, float kValue) const noexcept;
    float slopeAt (float x, float kValue) const noexcept;
    float kAtSlope (float desiredSlope) const noexcept;

    double sr = 48000.0;
    // static curve
    float dbThreshold = 1e9f, dbKnee = -1.0f, ratioValue = -1.0f;
    float linearThreshold = 0, slope = 1, kneeThresholdDb = 0, kneeThreshold = 0, yKneeThresholdDb = 0, k = 1;
    // envelope state
    float detectorAverage = 0, compressorGain = 1, maxAttackCompressionDiffDb = -1, meteringGainDb = 0, meteringReleaseK = 0;
    // pre-delay
    std::array<std::array<float, maxPreDelayFrames>, maxChannels> preDelay {};
    int preDelayRead = 0, preDelayWrite = 0, lastPreDelayFrames = -1;
};
} // namespace bb::dsp
