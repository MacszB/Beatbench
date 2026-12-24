#pragma once

#include "engine/PluginVoice.h"
#include "engine/Mixer.h"
#include "engine/Scheduler.h"
#include "engine/Voices.h"
#include "sampler/SamplerVoice.h"
#include "vocals/TakeStore.h"

#include <atomic>
#include <functional>
#include <vector>

namespace bb::engine
{
// audio.js A.render: the song, its loop or the current pattern, rendered offline through
// the same mixer, scheduler and voices as playback. The schedule is made up front (as the
// web app does in an OfflineAudioContext); voices are built just before their quantum.
struct SongRenderOptions
{
    juce::String what = "song"; // song | loop | pattern
    int repeats = 1;            // pattern repeats
    bool tail = true;           // 3 s of tail, else 0.4 s
    double sampleRate = 44100;
    unsigned seed = 1;          // noise and the reverb impulse (Math.random in the web app)
    bool bypassDynamics = false; // diagnostics
    bool rawMaster = false;      // before the finish and the limiter (mix/Finish works them out from it)
    std::map<juce::String, std::unique_ptr<dsp::LoudnessMeter>>* probes = nullptr; // filled: each channel as it is in the mix
    const std::atomic<bool>* stop = nullptr; // ends it early (what is there so far)
    std::function<void (double)> onProgress;
    std::vector<float>* quantumMs = nullptr; // the performance test: each quantum's render time
    std::vector<float>* buildMs = nullptr;   // and the part of it spent making the voices that start in it
    // VST3 plug-ins (Phase 9): the render's own instances (made from the saved state at this rate, in
    // non-realtime mode); the effects' delay is taken off the start, so the file begins on time
    std::shared_ptr<const PluginVoices> plugins;
    std::shared_ptr<const FxChains> fx;
};

struct SongRenderResult
{
    std::vector<float> left, right;
    double seconds = 0;
    int voicesPlayed = 0;
};

SongRenderResult renderSong (const juce::var& project, const SongRenderOptions& options = {},
                             const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());

// The export's level rule (export.js encode): turned down only if the peak is above
// -0.2 dB, so the file never clips. Returns the gain it applied.
double exportGain (const std::vector<float>& left, const std::vector<float>& right);

// audio.js click: one metronome click (kind 0 click, 1 woodblock, 2 beep), 70 ms, mono.
std::vector<float> metronomeClick (double sampleRate, int kind, bool accent, float volume);

// The renderer's moving parts, for tests and the live engine to reuse.
class VoiceMixer final : public ScheduleTarget
{
public:
    VoiceMixer (Mixer& mixer, VoiceContext& context, const model::SoundCatalog& sounds);

    void setProject (const juce::var& project) { S = project; }
    // VST3 instruments on channels (Phase 9): their notes go to them as MIDI, and they play into their strips
    void setPlugins (std::shared_ptr<const PluginVoices> p) { plugins = std::move (p); paramChanges.clear(); }
    void dropParamChanges() noexcept { paramChanges.clear(); } // (the effects were replaced)

    // ScheduleTarget: params, drives and ducks go to the mixer; notes are kept in time order.
    void trigger (const NoteTrigger& note) override;
    void setParam (const juce::String& id, Param which, double value, double t, double tc) override { mixer.setParam (id, which, value, t, tc); }
    void setDrive (const juce::String& id, double d) override { mixer.setDrive (id, d); }
    void pluginParam (const juce::String& strip, const juce::String& slot, int index, double value, double t) override;
    void duck (const juce::String& id, double t, double amount, double release) override { mixer.duck (id, t, amount, release); }
    void ascHit (double t, double v, bool fixed) override { mixer.ascHit (t, v, fixed); }
    void click (double t, bool accent) override; // audio.js click: into the master
    // the metronome's sound (metroSound: 0 click, 1 woodblock, 2 beep) and volume (metroVol)
    std::atomic<int> clickKind { 0 };
    std::atomic<float> clickVolume { .7f };
    // audio.js audioClip / clipSrc: a stretch of a vocal take, with 4 ms fades, into its track's chain
    void audioClip (const juce::var& clip, double pos, double nextT, double stepSeconds) override;
    void markFresh() noexcept { fresh = true; freshPos = -1; } // after starting or seeking: clips under way start partway in
    // where a take's audio comes from (the processed take when there is one); by default the take store
    std::function<std::shared_ptr<const vocals::TakeAudio> (const juce::String& takeId)> takeAudio;
    void stopClips (double at);
    void cutSong (double at); // the song jumps: every song note and vocal clip that sounds ends in 20 ms (audio.js cutVoices); live keys stay

    // One quantum (n <= 128): buildVoices() makes the voices that start before its end (it
    // allocates: in the app it runs off the audio thread), playQuantum() plays every voice into
    // its strip and runs the mixer (no allocation). renderQuantum() does both.
    void buildVoices (int n);
    void playQuantum (float* const* out, int offset, int n) noexcept;
    void renderQuantum (float* const* out, int offset, int n)
    {
        buildVoices (n);
        playQuantum (out, offset, n);
    }

    int voicesPlayed() const noexcept { return played; }
    void dropPending() { pending.erase (pending.begin() + static_cast<std::ptrdiff_t> (next), pending.end()); } // notes not started yet
    size_t activeVoices() const noexcept { return active.size() + samplers.size(); }
    // nothing sounding or about to (no voices, notes, clips or clicks) and no plug-in instrument (its own
    // window can play notes): the live player may stop running the mixer once the output is silent
    bool quiet() const noexcept
    {
        return active.empty() && samplers.empty() && clips.empty() && clicks.empty() && next >= pending.size() && (plugins == nullptr || plugins->empty());
    }
    // Stop: sounding sampler notes fade out at `at` (audio.js stopSmp); other voices ring out.
    void stopSamplers (double at);
    void stopGlides (double at); // notes carried on by Glide end (Stop, and playing on from somewhere else)

    // Live notes (MIDI input): a note held until liveOff with the same key. Synth sounds fade out
    // over a short release then; drum one-shots and one-shot samples ring out; a sampler with its
    // envelope or loop on releases as its envelope says. Render thread.
    void liveOn (const juce::var& channel, int note, double velocity, juce::uint32 key, double now);
    void liveOff (juce::uint32 key, double at);
    void livePanic (double at); // every live note off at once
    void stopPlugins (double at); // Stop: plug-in instruments let go of their notes
    void liveBend (juce::uint32 key, double cents); // pitch bend on a live note (also while it releases)
    int liveNotes() const noexcept;

private:
    // Where a gliding voice's pitch is and goes (semitones from the note it was built for).
    struct Slide
    {
        struct Leg { double t, len, pitch; }; // from t on it moves to pitch, taking len
        double base = 0, p0 = 0;              // the voice's own note; the pitch the first leg starts from
        std::vector<Leg> legs;                // in time order
        size_t leg = 0;
        double at (double t) noexcept; // t never goes back
        void go (double t, double len, double pitch);
    };
    struct Active
    {
        std::unique_ptr<VoiceGraph> voice;
        std::shared_ptr<Strip> strip;
        juce::uint32 liveKey = 0;             // a live note's key (0: a song note)
        juce::uint32 bendKey = 0;             // the same, kept after the key is let go
        double releaseAt = 1e300, releaseLen = 0; // a live note let go: it fades out from releaseAt
        std::shared_ptr<Slide> slide {};
        double bend = 0; // the pitch wheel (cents), for a voice that slides
    };
    Mixer& mixer;
    VoiceContext& cx;
    const model::SoundCatalog& sounds;
    juce::var S;
    std::shared_ptr<const PluginVoices> plugins;
    struct ParamChange { double t; juce::AudioProcessorParameter* p; float v; };
    std::vector<ParamChange> paramChanges; // in time order
    PluginVoice* pluginOf (const juce::String& channelId) const;
    std::vector<NoteTrigger> pending; // sorted by time once scheduling is done
    size_t next = 0;
    bool sorted = false;
    std::vector<Active> active;
    struct SamplerActive
    {
        juce::String channelId;
        sampler::SamplerNote note;
        std::shared_ptr<Strip> strip;
        juce::uint32 liveKey = 0, bendKey = 0;
        bool gated = false; // its envelope or loop follows the key
        double rel = .012;
        int engain = -1;    // (unused)
        std::shared_ptr<Slide> slide {};
        double bend = 0;
    };
    std::vector<SamplerActive> samplers;
    // The one voice of a channel that glides: the song's (by channel id) and the keyboard's ("live:" + id)
    struct Mono
    {
        std::shared_ptr<Slide> slide; // the voice's (its Active or SamplerActive holds it too)
        double gateEnd = -1e9;        // until when it is held
        double voiceEnd = -1e9;       // how long the voice was built to last
        std::vector<std::pair<juce::uint32, int>> keys; // held keys and their notes, the latest last
        juce::uint32 voiceKey = 0;
    };
    std::map<juce::String, Mono> monos;
    void cutSlide (const std::shared_ptr<Slide>& s, double at); // the voice before: gone in 12 ms
    bool sounding (const std::shared_ptr<Slide>& s) const;
    // the pitch a new voice's slide starts from, and the slide itself; ends the voice before it
    std::shared_ptr<Slide> startSlide (Mono& m, double t, double pitch, double seconds, bool connected, bool always);
    bool carryOn (const NoteTrigger& note); // a legato note: the voice that sounds goes on to it
    struct ClipSrc
    {
        std::shared_ptr<const vocals::TakeAudio> take;
        juce::String channelId;
        double when, off, dur, stopAt = 1e300;
    };
    std::vector<ClipSrc> clips;
    struct Click
    {
        double t;
        std::vector<float> samples;
    };
    std::vector<Click> clicks;
    bool fresh = true;
    double freshPos = -1;
    int played = 0;
};
} // namespace bb::engine
