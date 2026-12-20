#pragma once

#include "engine/SongRender.h"

#include <atomic>
#include <memory>
#include <mutex>

// Live playback. A high-priority thread runs the same mixer, scheduler, transport and voices as
// the offline export (so playback sounds exactly like an export) a few tens of milliseconds ahead
// of the audio device, into a lock-free ring buffer; the audio callback only copies from it, so the
// audio thread never allocates or locks. Commands (play, stop, project changes) come from the
// message thread under a lock that only the two non-audio threads take. See docs/DECISIONS.md.
namespace bb::engine
{
class LivePlayer final : private juce::Thread
{
public:
    LivePlayer();
    ~LivePlayer() override;

    // Message thread: (re)start rendering for a device. Not real-time safe.
    void prepare (double sampleRate);
    void release();

    // Message thread.
    void setProject (const juce::var& project); // after every edit: params follow at once, notes from the next step
    void play();
    void stop();
    bool isPlaying() const noexcept { return playing.load(); }
    // The song step being heard now (fractional), for the position display and playheads.
    double currentStep() const noexcept;

    // Audio thread: adds the rendered audio to the outputs (silence if the renderer is behind).
    void read (float* const* outputs, int numOutputs, int numSamples) noexcept;

    static constexpr double aheadSeconds = 0.04;

private:
    void run() override;
    void renderOne(); // one quantum, on the render thread

    double sr = 48000;
    std::mutex lock; // message thread <-> render thread only
    juce::var project, pendingProject;
    bool projectChanged = false, startRequested = false, stopRequested = false;

    // render thread state
    std::unique_ptr<Mixer> mixer;
    std::unique_ptr<VoiceContext> context;
    std::unique_ptr<Scheduler> scheduler;
    std::unique_ptr<VoiceMixer> voices;
    Transport transport;

    // the ring buffer (render thread writes, audio thread reads)
    juce::AbstractFifo fifo { 1 };
    std::vector<float> ringL, ringR;

    std::atomic<bool> playing { false };
    std::atomic<double> renderedTime { 0 }, heardTime { 0 }, stepAtRendered { 0 }, stepSeconds { .125 };
};
} // namespace bb::engine
