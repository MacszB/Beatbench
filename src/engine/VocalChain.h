#pragma once

#include "dsp/Biquad.h"
#include "dsp/Compressor.h"
#include "dsp/Primitives.h"

#include <juce_core/juce_core.h>

// The live half of a vocal track's voice changer (audio.js vchain / vset): compressor, de-esser,
// radio, growl, crush, ring modulator, stereo doubler, tone and air. Mono in, stereo out, into the
// track's strip. One per vocal channel; settings from ch.vox.fx.
namespace bb::engine
{
class VocalChain
{
public:
    VocalChain (double sampleRate, double now);
    void set (const juce::var& fx, double t, bool bypass); // vset
    // n <= 128 samples of `in` (mono); adds the stereo result to outL / outR
    void process (const float* in, float* outL, float* outR, int n) noexcept;

private:
    double sr;
    dsp::Compressor comp;
    dsp::AutomatedParam mk { 1.0f };
    dsp::Biquad dsL1, dsL2, dsH1, dsH2, dsEnv, rHp, rLp, gLp, cLp, tLo, tHi, air;
    dsp::WaveShaper dsRect, dsCurve, gSh, cSh;
    dsp::AutomatedParam rDry { 1.0f }, rWet { 0.0f }, gDry { 1.0f }, gWet { 0.0f }, cDry { 1.0f }, cWet { 0.0f }, aDry { 1.0f }, aWet { 0.0f }, dW { 0.0f };
    dsp::AutomatedParam oscF { 55.0f };
    dsp::Delay d1 { .06 }, d2 { .06 };
    double ph = 0, l1 = 0, l2 = 0;
    int dk = -1, gk = -1, ck = -1;
};
} // namespace bb::engine
