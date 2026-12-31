#pragma once

#include <array>

#include "engine/InputFeed.h"
#include "engine/VocalChain.h"
#include <juce_audio_devices/juce_audio_devices.h>

#include "engine/TestTone.h"

namespace bb::engine { class LivePlayer; }

#include <atomic>
#include <limits>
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
        // a clip still being rendered: samples before `ready` may be played; playback waits there
        std::atomic<size_t> ready { std::numeric_limits<size_t>::max() };
        bool loops = false;  // starts over from `loopFrom` when it ends (all of it must be ready)
        size_t loopFrom = 0, startAt = 0;
        bool keepsPlace = false; // it takes over where the clip playing now is, when that is a loop of the same length
        bool joins = false; // it carries on from the clip playing now (a changed setting): it fades in as that one fades out
    };
    void playClip (std::shared_ptr<const Clip> clip);
    void stopClip() { playClip (nullptr); }
    bool isClipPlaying() const noexcept { return clipPlaying.load(); }
    // this clip (the last one started) still playing: a take's play button shows Stop while it is
    bool isClipPlaying (const Clip* c) const noexcept { return c != nullptr && c == lastStarted && clipPlaying.load(); }

    // Recording (vocals.js record): the first two inputs, each into its own lock-free ring that the
    // message thread empties with takeRecorded (often: the rings hold 20 s). The caller picks the input
    // that has the voice (pickInput). The input's level is always measured.
    void startRecording();
    void stopRecording() noexcept { recording.store (false); }
    bool isRecording() const noexcept { return recording.load(); }
    void takeRecorded (std::vector<float>& in1, std::vector<float>& in2); // message thread; in2 stays empty with one input
    float getInputPeak() noexcept { return inputPeak.exchange (0.0f); }
    float getChannelPeak (int c) noexcept { return c >= 0 && c < 8 ? chanPeak[static_cast<size_t> (c)].exchange (0.0f) : 0.0f; } // since the last call
    int getInputCount() const noexcept { return inputCount.load(); }
    void setMonitoring (bool on) noexcept { monitor.store (on); } // hear the input while recording (no added delay)
    // Settings' "Monitor through the track's effects" (vocals.js monitorFx): the vocal track's voice
    // effects (engine::VocalChain) and its volume and pan, run on the monitored input in the audio
    // callback, so it costs no delay; the reverb and delay sends are left out. Null: dry. Message thread.
    struct MonitorFx
    {
        MonitorFx (double sampleRate, const juce::var& fx, double volume, double pan);
        engine::VocalChain chain;
        float gainL = 1, gainR = 1;
    };
    void setMonitorFx (std::shared_ptr<MonitorFx> fx);
    // an armed audio track's input for the live player (it plays it through the track's strip)
    engine::InputFeed& inputFeed() noexcept { return feed; }
    // A microphone on another device (a headset on the PC while playback is on an ASIO interface): its
    // callback hands its input to pushInput instead of the device's own inputs being used. Monitoring
    // passes it through a short ring when both run at the same rate. Change it only while not recording.
    void setExternalInput (bool on, bool sameRate) noexcept { externalInput.store (on); externalSameRate.store (sameRate); }
    bool hasExternalInput() const noexcept { return externalInput.load(); }
    void pushInput (const float* const* inputs, int numInputs, int numSamples) noexcept; // the input's audio thread
    // let the clip go: it fades out over about 10 ms (a key let go, Stop in the sampler)
    // the clip started last fades out (message thread). The fade names its clip, so a stop that comes
    // before the audio thread has even begun the clip still stops it.
    void fadeClip() noexcept { fadeTarget.store (lastStarted, std::memory_order_release); }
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
    // message thread only: the clips started, each with the block count when the next one replaced it. One is let go only
    // when the audio thread has begun a block since and isn't reading it any more
    struct Kept { std::shared_ptr<const Clip> clip; juce::uint64 replacedAt = 0; };
    std::deque<Kept> keepAlive;
    std::atomic<juce::uint64> blocksDone { 0 };
    std::atomic<const Clip*> clipInUse { nullptr }, tailInUse { nullptr };
    const Clip* lastStarted = nullptr;                  // message thread only
    std::atomic<MonitorFx*> monFx { nullptr };
    engine::InputFeed feed;
    std::deque<std::shared_ptr<MonitorFx>> monFxAlive; // message thread only
    std::vector<float> monBuf = std::vector<float> (8192, 0.0f);
    void addMonitor (float* const* out, int numOut, const float* mono, int n) noexcept;
    const Clip* clip = nullptr;                      // audio thread only
    size_t clipPos = 0;                              // audio thread only
    size_t clipGiven = 0;                            // audio thread only: how much of it was played, loops and all
    bool clipOver = false;                           // audio thread only: a loop that has faded out
    const Clip* tail = nullptr;                      // audio thread only: the clip before it, fading out
    size_t tailPos = 0;
    int tailLeft = 0;
    std::atomic<bool> clipPlaying { false };
    std::atomic<bool> recording { false }, monitor { false }, externalInput { false }, externalSameRate { false };
    juce::AbstractFifo monFifo { 8192 };
    double monEnergy[2] { 0, 0 }; // input thread
    std::atomic<int> monSide { 0 };
    std::vector<float> monRing = std::vector<float> (8192);
    std::atomic<int> recInputs { 0 };
    std::atomic<float> inputPeak { 0.0f };
    std::array<std::atomic<float>, 8> chanPeak {};
    std::atomic<int> inputCount { 0 };
    juce::AbstractFifo recFifo { 1 };
    std::vector<float> recRing; // interleaved: input 1, input 2
    std::atomic<const Clip*> fadeTarget { nullptr };
    std::atomic<size_t> clipPlayedShared { 0 };
    int fadeLeft = -1; // audio thread only
    static constexpr int fadeLength = 512;
    std::atomic<bool> deviceRunning { false };
    std::atomic<engine::LivePlayer*> live { nullptr };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
// A recording's two inputs as one voice. One clearly louder than the other is used alone (a mic in one
// input, nothing in the other). Two that carry the same signal (a stereo or doubled source: correlation
// above 0.95) are mixed. Otherwise, as with a laptop's mic array (two mics a few centimetres apart), the
// louder one is used: mixing them would cancel parts of the voice (a thin, hollow sound).
// chosen: 1 or 2 for one input, 0 for both mixed.
std::vector<float> pickInput (const std::vector<float>& in1, const std::vector<float>& in2, int& chosen);

} // namespace bb
