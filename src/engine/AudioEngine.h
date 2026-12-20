#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "engine/TestTone.h"

#include <atomic>

namespace bb
{
// The device callback. In Phase 0 it only plays the test tone; the song
// engine (snapshots, scheduler, mixer) arrives in Phase 1.
//
// Thread rules (plan: Backbone architecture > Threads): the audio callback
// never allocates, locks, logs or touches files. The message thread talks to
// it through atomics only.
class AudioEngine final : public juce::AudioIODeviceCallback
{
public:
    AudioEngine() = default;

    // Message thread
    void setTestToneEnabled (bool shouldPlay) noexcept { toneEnabled.store (shouldPlay); }
    bool isTestToneEnabled() const noexcept { return toneEnabled.load(); }

    // Peak of the last block (any thread), for a simple meter.
    float getOutputPeak() const noexcept { return outputPeak.load(); }
    double getSampleRate() const noexcept { return sampleRate.load(); }

    // Renders one block without a device (offline use and tests).
    void renderBlock (float* const* outputs, int numOutputs, int numSamples) noexcept;
    void prepare (double newSampleRate) noexcept;

    // juce::AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

private:
    TestTone tone;
    std::atomic<bool> toneEnabled { false };
    bool toneWasEnabled = false; // audio thread only
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<double> sampleRate { 48000.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
} // namespace bb
