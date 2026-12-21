#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "engine/TestTone.h"

namespace bb::engine { class LivePlayer; }

#include <atomic>
#include <deque>
#include <memory>
#include <vector>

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

    // A one-shot stereo clip at the device rate (the A/B debug panel). Message thread: the engine
    // keeps the last few clips alive, so the audio thread can finish reading a replaced one.
    struct Clip
    {
        std::vector<float> left, right;
    };
    void playClip (std::shared_ptr<const Clip> clip);
    void stopClip() { playClip (nullptr); }
    bool isClipPlaying() const noexcept { return clipPlaying.load(); }

    // Recording (vocals.js record): the input (channel 0 or 1, or -1 for both mixed) goes into a lock-free
    // ring the message thread empties with takeRecorded. The input's level is always measured.
    void startRecording (int inputChannel);
    void stopRecording() noexcept { recording.store (false); }
    bool isRecording() const noexcept { return recording.load(); }
    void takeRecorded (std::vector<float>& appendTo); // message thread
    float getInputPeak() noexcept { return inputPeak.exchange (0.0f); }
    void setMonitoring (bool on) noexcept { monitor.store (on); } // hear the input while recording (dry: no added delay)
    // let the clip go: it fades out over about 10 ms (a key let go, Stop in the sampler)
    void fadeClip() noexcept { fadeRequest.fetch_add (1, std::memory_order_release); }
    // how far the clip has played, in samples (for playheads)
    size_t clipPlayed() const noexcept { return clipPlayedShared.load (std::memory_order_relaxed); }
    bool isDeviceRunning() const noexcept { return deviceRunning.load(); }

    // Live playback (set once, before the device starts; prepared for the device's rate when it starts).
    void setLivePlayer (engine::LivePlayer* player) noexcept { live.store (player); }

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

    std::atomic<const Clip*> nextClip { nullptr }; // published by the message thread
    std::deque<std::shared_ptr<const Clip>> keepAlive; // message thread only
    const Clip* clip = nullptr;                      // audio thread only
    size_t clipPos = 0;                              // audio thread only
    std::atomic<bool> clipPlaying { false };
    std::atomic<bool> recording { false }, monitor { false };
    std::atomic<int> recChannel { -1 };
    std::atomic<float> inputPeak { 0.0f };
    juce::AbstractFifo recFifo { 1 };
    std::vector<float> recRing;
    std::atomic<int> fadeRequest { 0 };
    std::atomic<size_t> clipPlayedShared { 0 };
    int fadeSeen = 0, fadeLeft = -1; // audio thread only
    static constexpr int fadeLength = 512;
    std::atomic<bool> deviceRunning { false };
    std::atomic<engine::LivePlayer*> live { nullptr };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
} // namespace bb
