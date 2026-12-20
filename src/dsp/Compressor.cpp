#include "dsp/Compressor.h"

#include "dsp/Biquad.h" // quantum

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr float piOverTwo = 1.57079632679489661923f;
constexpr float preDelaySeconds = 0.006f;
constexpr float releaseZone1 = 0.09f, releaseZone2 = 0.16f, releaseZone3 = 0.42f, releaseZone4 = 0.98f;
constexpr float spacingDb = 5.0f;
constexpr float satReleaseTime = 0.0025f;
constexpr float meteringReleaseTimeConstant = 0.325f;

float dbToLinear (float db) noexcept { return std::pow (10.0f, 0.05f * db); }
float linearToDb (float x) noexcept { return 20.0f * std::log10 (x); }
} // namespace

Compressor::Compressor() noexcept
    : threshold (-24.0f, -100.0f, 0.0f), knee (30.0f, 0.0f, 40.0f), ratio (12.0f, 1.0f, 20.0f),
      attack (0.003f, 0.0f, 1.0f), release (0.25f, 0.0f, 1.0f)
{
}

void Compressor::prepare (double sampleRate, double startTime) noexcept
{
    sr = sampleRate;
    for (auto* p : { &threshold, &knee, &ratio, &attack, &release })
        p->prepare (sampleRate, startTime);
    meteringReleaseK = static_cast<float> (1.0 - std::exp (-1.0 / (sampleRate * meteringReleaseTimeConstant)));
    reset();
}

void Compressor::reset() noexcept
{
    // Chromium starts the detector at 0, which clamps the gain at start-up for about a second:
    // a browser defect, not reproduced. At 1 the compressor starts relaxed.
    detectorAverage = 1;
    compressorGain = 1;
    meteringGainDb = 0;
    maxAttackCompressionDiffDb = -1;
    for (auto& ch : preDelay)
        ch.fill (0.0f);
    lastPreDelayFrames = -1;
}

float Compressor::kneeCurve (float x, float kValue) const noexcept
{
    // Linear up to the threshold, then an exponential approaching threshold + 1/k.
    if (x < linearThreshold)
        return x;
    return linearThreshold + (1 - std::exp (-kValue * (x - linearThreshold))) / kValue;
}

float Compressor::saturate (float x) const noexcept
{
    if (x < kneeThreshold)
        return kneeCurve (x, k);
    const float yDb = yKneeThresholdDb + slope * (linearToDb (x) - kneeThresholdDb); // constant ratio after the knee
    return dbToLinear (yDb);
}

float Compressor::slopeAt (float x) const noexcept { return slopeAt (x, k); }

float Compressor::slopeAt (float x, float kValue) const noexcept
{
    if (x < linearThreshold)
        return 1;
    const float x2 = x * 1.001f;
    const float xDb = linearToDb (x), x2Db = linearToDb (x2);
    const float yDb = linearToDb (kneeCurve (x, kValue)), y2Db = linearToDb (kneeCurve (x2, kValue));
    return (y2Db - yDb) / (x2Db - xDb);
}

float Compressor::kAtSlope (float desiredSlope) const noexcept
{
    const float x = dbToLinear (dbThreshold + dbKnee);
    float minK = 0.1f, maxK = 10000.0f, kValue = 5.0f;
    for (int i = 0; i < 15; ++i)
    {
        if (slopeAt (x, kValue) < desiredSlope)
            maxK = kValue; // k too high
        else
            minK = kValue;
        kValue = std::sqrt (minK * maxK);
    }
    return kValue;
}

void Compressor::setStaticCurve (float thresholdDb, float kneeDb, float r) noexcept
{
    if (thresholdDb == dbThreshold && kneeDb == dbKnee && r == ratioValue)
        return;
    dbThreshold = thresholdDb;
    linearThreshold = dbToLinear (thresholdDb);
    dbKnee = kneeDb;
    ratioValue = r;
    slope = 1 / r;
    k = kAtSlope (1 / r);
    kneeThresholdDb = thresholdDb + kneeDb;
    kneeThreshold = dbToLinear (kneeThresholdDb);
    yKneeThresholdDb = linearToDb (kneeCurve (kneeThreshold, k));
}

void Compressor::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, maxChannels);
    for (int offset = 0; offset < numSamples; offset += quantum)
        processQuantum (in, out, numChannels, offset, std::min (quantum, numSamples - offset));
}

void Compressor::processQuantum (const float* const* in, float* const* out, int numChannels, int offset, int n) noexcept
{
    setStaticCurve (threshold.processKRate (n), knee.processKRate (n), ratio.processKRate (n));
    const float attackTime = std::max (0.001f, attack.processKRate (n));
    const float releaseTime = release.processKRate (n);
    const auto fs = static_cast<float> (sr);

    // Makeup gain (Chromium's empirical tuning).
    const float masterLinearGain = std::pow (1.0f / saturate (1.0f), 0.6f);

    const float attackFrames = attackTime * fs;
    const float releaseFrames = fs * releaseTime;
    const float satReleaseFrames = satReleaseTime * fs;

    // Adaptive release: a 4th-order polynomial through four release zones.
    const float y1 = releaseFrames * releaseZone1, y2 = releaseFrames * releaseZone2;
    const float y3 = releaseFrames * releaseZone3, y4 = releaseFrames * releaseZone4;
    const float kA = 0.9999999999999998f * y1 + 1.8432219684323923e-16f * y2 - 1.9373394351676423e-16f * y3 + 8.824516011816245e-18f * y4;
    const float kB = -1.5788320352845888f * y1 + 2.3305837032074286f * y2 - 0.9141194204840429f * y3 + 0.1623677525612032f * y4;
    const float kC = 0.5334142869106424f * y1 - 1.272736789213631f * y2 + 0.9258856042207512f * y3 - 0.18656310191776226f * y4;
    const float kD = 0.08783463138207234f * y1 - 0.1694162967925622f * y2 + 0.08588057951595272f * y3 - 0.00429891410546283f * y4;
    const float kE = -0.042416883008123074f * y1 + 0.1115693827987602f * y2 - 0.09764676325265872f * y3 + 0.028494263462021576f * y4;

    // Pre-delay (fixed 6 ms in Web Audio).
    const int preDelayFrames = std::min (static_cast<int> (preDelaySeconds * fs), maxPreDelayFrames - 1);
    if (preDelayFrames != lastPreDelayFrames)
    {
        lastPreDelayFrames = preDelayFrames;
        for (auto& ch : preDelay)
            ch.fill (0.0f);
        preDelayRead = 0;
        preDelayWrite = preDelayFrames;
    }

    int frame = 0;
    while (frame < n)
    {
        // Desired gain for this division.
        if (std::isnan (detectorAverage) || std::isinf (detectorAverage))
            detectorAverage = 1;
        const float desiredGain = detectorAverage;
        const float scaledDesiredGain = std::asin (desiredGain) / piOverTwo; // pre-warp for the sine warp below

        float envelopeRate;
        const bool isReleasing = scaledDesiredGain > compressorGain;
        float compressionDiffDb = linearToDb (compressorGain / scaledDesiredGain);
        if (isReleasing)
        {
            maxAttackCompressionDiffDb = -1;
            if (std::isnan (compressionDiffDb) || std::isinf (compressionDiffDb))
                compressionDiffDb = -1;
            float x = std::clamp (compressionDiffDb, -12.0f, 0.0f);
            x = 0.25f * (x + 12);
            const float x2 = x * x, x3 = x2 * x, x4 = x2 * x2;
            const float adaptiveReleaseFrames = kA + kB * x + kC * x2 + kD * x3 + kE * x4;
            envelopeRate = dbToLinear (spacingDb / adaptiveReleaseFrames);
        }
        else
        {
            if (std::isnan (compressionDiffDb) || std::isinf (compressionDiffDb))
                compressionDiffDb = 1;
            if (maxAttackCompressionDiffDb == -1 || maxAttackCompressionDiffDb < compressionDiffDb)
                maxAttackCompressionDiffDb = compressionDiffDb;
            const float effAttenDiffDb = std::max (0.5f, maxAttackCompressionDiffDb);
            const float x = 0.25f / effAttenDiffDb;
            envelopeRate = 1 - std::pow (x, 1 / attackFrames);
        }

        const int end = std::min (n, frame + divisionFrames);
        for (; frame < end; ++frame)
        {
            float compressorInput = 0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float s = in[ch][offset + frame];
                preDelay[static_cast<size_t> (ch)][static_cast<size_t> (preDelayWrite)] = s;
                compressorInput = std::max (compressorInput, std::abs (s));
            }

            // Shaped power on the undelayed input.
            const float absInput = compressorInput;
            const float shaped = saturate (absInput);
            const float attenuation = absInput <= 0.0001f ? 1 : shaped / absInput;
            const float attenuationDb = std::max (2.0f, -linearToDb (attenuation));
            const float satReleaseRate = dbToLinear (attenuationDb / satReleaseFrames) - 1;
            const float rate = attenuation > detectorAverage ? satReleaseRate : 1;
            detectorAverage += (attenuation - detectorAverage) * rate;
            detectorAverage = std::min (1.0f, detectorAverage);
            if (std::isnan (detectorAverage) || std::isinf (detectorAverage))
                detectorAverage = 1;

            if (envelopeRate < 1)
                compressorGain += (scaledDesiredGain - compressorGain) * envelopeRate; // attack
            else
                compressorGain = std::min (1.0f, compressorGain * envelopeRate); // release

            const float postWarpGain = std::sin (piOverTwo * compressorGain);
            const float totalGain = masterLinearGain * postWarpGain;

            const float dbRealGain = 20 * std::log10 (postWarpGain);
            if (dbRealGain < meteringGainDb)
                meteringGainDb = dbRealGain;
            else
                meteringGainDb += (dbRealGain - meteringGainDb) * meteringReleaseK;

            for (int ch = 0; ch < numChannels; ++ch)
                out[ch][offset + frame] = preDelay[static_cast<size_t> (ch)][static_cast<size_t> (preDelayRead)] * totalGain;

            preDelayRead = (preDelayRead + 1) % maxPreDelayFrames;
            preDelayWrite = (preDelayWrite + 1) % maxPreDelayFrames;
        }
    }
}
} // namespace bb::dsp
