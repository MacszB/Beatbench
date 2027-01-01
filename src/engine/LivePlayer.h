#pragma once

#include <map>

#include "engine/AscPreview.h"
#include "engine/InputFeed.h"
#include "engine/SongRender.h"

#include <array>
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
    void setProject (const juce::var& project, bool sameNotes = false); // after every edit: params follow at once, notes from the next step
    void play();
    void stop();
    void hold(); // while playing: wait, silent, until seek (the playhead is being dragged)
    void seek (double songStep); // while playing: carry on from this step (audio.js seek; the roll's playhead drag)
    bool isPlaying() const noexcept { return playing.load(); }
    // The song step being heard now (fractional), for the position display and playheads.
    double currentStep() const noexcept;
    double secondsPerStep() const noexcept { return stepSeconds.load(); }

    // Audio thread: adds the rendered audio to the outputs (silence if the renderer is behind).
    void read (float* const* outputs, int numOutputs, int numSamples) noexcept;

    // How far ahead it renders (the Audio engine setting): live notes are heard this much later.
    void setAhead (double seconds) noexcept { ahead = std::clamp (seconds, .003, .2); }
    double aheadTime() const noexcept { return ahead.load(); }

    // Live notes (MIDI input), from any thread: they start in the next quantum the renderer makes.
    struct LiveEvent
    {
        enum Type : uint8_t { noteOn, noteOff, panic, bend };
        Type type = noteOn;
        char channel[32] {}; // the target channel's id
        int note = 60;
        float velocity = .8f;
        juce::uint32 key = 0; // pairs a note-off with its note-on
        float cents = 0;      // bend: the key's pitch bend
    };
    void live (const LiveEvent& e) noexcept;
    // Audio thread, once per block: the renderer may need to make more
    void wake() noexcept { notify(); }
    void setSidechainBypass (bool on) noexcept { ascBypass = on ? 1 : 0; } // the held Bypass button
    // the metronome: on or off, its sound (0 click, 1 woodblock, 2 beep), volume (metroVol) and accent
    void setMetronome (bool on, int kind, float volume, bool accent) noexcept
    {
        metro = on;
        metroKind = kind;
        metroVol = volume;
        metroAccent = accent;
    }
    bool metronomeOn() const noexcept { return metro.load(); }

    // The sidechain's Preview (a kick and a held chord through the current settings), while stopped;
    // playing stops it. Any thread.
    void setAscPreview (bool on) noexcept { previewWant = on; }
    // VST3 instruments (Phase 9): the channels' plug-ins, made and prepared by the app. Message thread;
    // the app keeps them alive (and destroys them on the message thread) after replacing the map.
    void setPlugins (std::shared_ptr<const PluginVoices> p);
    void setFx (std::shared_ptr<const FxChains> fx); // the strips' and master's effects (the same way)
    // an armed audio track: its input (from the feed) played through its strip; empty id: none
    void setInputStrip (InputFeed* feed, const juce::String& channelId);
    bool ascPreviewing() const noexcept { return previewOn.load(); }
    // Where the sidechain's dip is as heard now (the preview's or the song's), for the curve's playhead
    // and the gain-reduction bars: phase 0..1 of the latest dip and its level; step: the preview's
    // 16th step (-1 when not previewing).
    struct AscNow
    {
        bool valid = false;
        float phase = 0, lvl = 0;
        int step = -1;
    };
    AscNow ascNow() const noexcept { return { ascValid.load(), ascPhase.load(), ascLvl.load(), ascStep.load() }; }

    // The mixer's meters and one strip's recent output (for the spectrum and scope), for the UI.
    std::pair<float, float> takeMeter (const juce::String& channelId); // peaks since the last call; "master" for the master
    void setTap (const juce::String& channelId);                        // which strip the tap follows ("master")
    int readTap (float* dest, int n);                                   // the latest n samples (mono), oldest first
    // blocks the device asked for that were not all rendered yet (a crackle each)
    int underruns() const noexcept { return shortReads.load(); }
    // how hard the renderer works: the time a quantum takes to make over the time it lasts (1 = all of it),
    // the average and the peak since the last call (the Debug window shows them; above 1 it can't keep up)
    std::pair<float, float> takeLoad() noexcept { return { loadAvg.load(), loadPeak.exchange (0.0f) }; }

private:
    void run() override;
    void renderOne(); // one quantum, on the render thread

    double sr = 48000;
    std::mutex lock; // message thread <-> render thread only
    juce::var ready, pendingProject; // (the newest copy, also for when the sound device starts again)
    juce::var copied;              // the last copy made for the render thread: its notes are used again when only a knob moved
    std::vector<juce::var> given;  // what the render thread got: let go here, never there (freeing a long song takes milliseconds)
    bool projectChanged = false, startRequested = false, stopRequested = false;
    double seekRequested = -1;
    bool holdRequested = false;

    // render thread state
    std::unique_ptr<Mixer> mixer;
    std::unique_ptr<VoiceContext> context;
    std::unique_ptr<Scheduler> scheduler;
    std::unique_ptr<VoiceMixer> voices;
    Transport transport;
    AscPreview preview;
    std::mutex pluginLock;
    std::shared_ptr<const PluginVoices> pendingPlugins;
    std::shared_ptr<const FxChains> pendingFx;
    InputFeed* inFeed = nullptr;
    juce::String inStrip;
    bool inPrimed = false;
    // idle: stopped, nothing sounding or coming, the output silent for a while: the mixer stops running
    // (its reverb, delay and compressors cost about a fifth of a core on silence) and only the clock moves
    int silentQuanta = 0;
    std::atomic<bool> idle { false };
    std::atomic<float> loadAvg { 0.0f }, loadPeak { 0.0f };
public:
    bool isIdle() const noexcept { return idle.load(); }
private:
    bool fxChanged = false;
    bool pluginsChanged = false;
    bool hasPlugins = false; // render thread

    // the ring buffer (render thread writes, audio thread reads)
    juce::AbstractFifo fifo { 1 };
    std::vector<float> ringL, ringR;

    std::atomic<bool> playing { false };
    std::atomic<double> ahead { .04 };
    std::atomic<int> shortReads { 0 };
    std::atomic<int> ascBypass { 0 };
    juce::SpinLock meterLock;
    std::map<juce::String, std::pair<float, float>> meters;
    juce::String tapId = "master";
    std::vector<float> tap = std::vector<float> (8192, 0.0f);
    size_t tapPos = 0;
    std::atomic<bool> metro { false }, metroAccent { true };
    std::atomic<int> metroKind { 0 };
    std::atomic<float> metroVol { .7f };
    int ascBypassWas = 0;
    juce::SpinLock liveLock;           // the MIDI threads push, the renderer takes
    std::array<LiveEvent, 256> liveQueue;
    int liveCount = 0;
    std::atomic<bool> previewWant { false }, previewOn { false }, ascValid { false };
    std::atomic<float> ascPhase { 0 }, ascLvl { 0 };
    std::atomic<int> ascStep { -1 };
    std::atomic<double> renderedTime { 0 }, heardTime { 0 }, stepAtRendered { 0 }, stepSeconds { .125 };
};
} // namespace bb::engine
