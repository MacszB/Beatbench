#include "engine/AudioEngine.h"

#include <algorithm>
#include <cmath>

namespace bb
{
void AudioEngine::prepare (double newSampleRate) noexcept
{
    sampleRate.store (newSampleRate);
    tone.prepare (newSampleRate);
}

void AudioEngine::renderBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            std::fill (outputs[ch], outputs[ch] + numSamples, 0.0f);

    const bool playTone = toneEnabled.load (std::memory_order_relaxed);
    if (playTone && ! toneWasEnabled)
        tone.reset(); // start each tone at phase 0, so it starts without a click
    toneWasEnabled = playTone;

    if (playTone)
        tone.addTo (outputs, numOutputs, numSamples);

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            for (int i = 0; i < numSamples; ++i)
                peak = std::max (peak, std::abs (outputs[ch][i]));

    outputPeak.store (peak, std::memory_order_relaxed);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                    float* const* outputChannelData,
                                                    int numOutputChannels,
                                                    int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    renderBlock (outputChannelData, numOutputChannels, numSamples);
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepare (device != nullptr ? device->getCurrentSampleRate() : 48000.0);
}

void AudioEngine::audioDeviceStopped()
{
    outputPeak.store (0.0f);
}
} // namespace bb
