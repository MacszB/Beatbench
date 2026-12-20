#include "engine/TestTone.h"

#include <cmath>
#include <numbers>

namespace bb
{
void TestTone::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    phase = 0.0;
}

void TestTone::addTo (float* const* out, int numChannels, int numSamples) noexcept
{
    const double increment = frequency / sampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto value = level * static_cast<float> (std::sin (2.0 * std::numbers::pi * phase));

        for (int ch = 0; ch < numChannels; ++ch)
            if (out[ch] != nullptr)
                out[ch][i] += value;

        phase += increment;
        if (phase >= 1.0)
            phase -= 1.0;
    }
}
} // namespace bb
