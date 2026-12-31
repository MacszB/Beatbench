#pragma once

#include "engine/SongTime.h"
#include <optional>
#include <set>

#include "model/SoundCatalog.h"

#include <juce_core/juce_core.h>

#include <map>
#include <optional>
#include <vector>

// The web app's step scheduler (audio.js grooveAt, fire, stepSong, stepPattern, applyAuto,
// duckMap, the transport's tick and A.render's loop), sending what it decides to a
// ScheduleTarget: the mixer and voices in the app, a recorder in the tests.
namespace bb::engine
{
// trig(ch, t, p, dur, vel, bend, step)
struct NoteTrigger
{
    juce::String channelId;
    double time = 0;
    std::optional<double> pitch; // none: a step plays the sound's own note
    double duration = .2, velocity = .85, bend = 0;
    bool step = false;
    std::optional<double> tone; // automated tone (E.RT) at this moment, if any
    // a note of a channel that glides (model/Portamento.h); times in seconds from `time`
    struct Glide
    {
        double seconds = 0;            // how long the slide takes
        bool legato = false, always = false;
        double hold = 0;               // until the notes connected to this one end
        double slack = 0;              // how much later swing and groove may move those
        bool last = true;              // none of them starts after this one
        double own = 0;                // until the next note starts, or the held ones end
        struct Back { double when, pitch, seconds; };
        std::vector<Back> returns; // back to a note still held
    };
    std::optional<Glide> glide {};
};

class ScheduleTarget
{
public:
    // The strip and master parameters automation moves (with setTargetAtTime).
    enum class Param { out, pan, rs, ds, lo, mid, hi, hz, master, ascamt };

    virtual ~ScheduleTarget() = default;
    virtual void trigger (const NoteTrigger& note) = 0;
    virtual void setParam (const juce::String& channelId, Param which, double value, double t, double timeConstant) = 0; // "g": master
    virtual void setDrive (const juce::String& channelId, double drive) = 0;
    // a VST3 parameter's lane (Phase 9): strip = channel id or "g"; slot = "inst" or an effect slot's uid;
    // value 0..1 (the plug-in's own), at time t
    virtual void pluginParam (const juce::String& strip, const juce::String& slot, int index, double value, double t)
    {
        juce::ignoreUnused (strip, slot, index, value, t);
    }
    virtual void duck (const juce::String& channelId, double t, double amount, double release) = 0; // audio.js env(), 'manual'
    virtual void audioClip (const juce::var& clip, double pos, double nextT, double stepSeconds) { juce::ignoreUnused (clip, pos, nextT, stepSeconds); }
    // audio.js ascHit: the automatic sidechain dips from t (fixed: the level is v, from the rhythm grid)
    virtual void ascHit (double t, double v, bool fixed) { juce::ignoreUnused (t, v, fixed); }
    // audio.js click: the metronome on a beat (accent: the first beat of a bar)
    virtual void click (double t, bool accent) { juce::ignoreUnused (t, accent); }
};

class Scheduler
{
public:
    explicit Scheduler (const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());

    // A project (B.S) to schedule from; recomputes solo and the duck map (duckMap).
    void setProject (const juce::var& project);
    const juce::var& project() const noexcept { return S; }

    // E.RT: automated tone per channel. reset() clears it (audio.js reset()).
    void reset() { tone.clear(); }

    // audio.js grooveAt: [timing offset in steps, velocity factor] for step l of a pattern.
    static std::pair<double, double> grooveAt (const juce::var& pattern, double l, const juce::var& channel, int channelIndex,
                                               const model::SoundCatalog& sounds);
    static double hash (double a, double b); // audio.js hash

    // left: how many steps of the pattern are still played from l on (a clip may end before the pattern does)
    void fire (const juce::var& pattern, double l, double t, double sd, ScheduleTarget& target, double left = 1e9);
    void stepSong (double pos, double nextT, double sd, ScheduleTarget& target);
    void stepPattern (const juce::var& pattern, double l, double nextT, double sd, ScheduleTarget& target);
    void applyAuto (const juce::var& lane, double v, double t, ScheduleTarget& target);

    // A.renderRange and A.render's loop (offline export): what = song | loop | pattern.
    struct Range { double a = 0, b = 0; };
    Range renderRange (const juce::String& what, int repeats = 1) const;
    void scheduleRender (const juce::String& what, int repeats, ScheduleTarget& target, double lead = .02);

private:
    struct Ducker { juce::String channelId; double amount, release; };
    const model::SoundCatalog& sounds;
    juce::var S;
    bool solo = false;
    std::map<juce::String, std::vector<Ducker>> duckers;
    std::set<juce::String> ascSources;      // duckMap._asc: hits on these channels trigger the sidechain
    std::optional<std::vector<double>> ascRhythm; // duckMap._rh
    std::map<juce::String, double> tone;
};

// The live transport (audio.js A.start / tick / seek): which step plays when. Phase 2 drives
// it from the audio clock; here it is plain logic on times you pass in.
class Transport
{
public:
    void start (Scheduler& scheduler, double now, double at = 0);
    void stop() noexcept { playing = false; }
    bool isPlaying() const noexcept { return playing; }
    double position() const noexcept { return pos; }
    double nextStepTime() const noexcept { return nextT; }
    SongTime at (const juce::var& S, double t) const; // where it is at this time, for the plug-ins
    void seek (Scheduler& scheduler, double step, double now);
    void hold() noexcept { nextT = heldT; } // nothing more is played until seek (or start)
    bool isHeld() const noexcept { return nextT >= heldT; }

    // Schedules every step that starts before now + ahead (audio.js tick()).
    void tick (Scheduler& scheduler, double now, double ahead, ScheduleTarget& target);

    // A.loopLen: the song's length in song mode, else the current pattern's.
    static double loopLen (const juce::var& S);

    bool metronome = false, metroAccent = true; // B.L.metro, the metroAccent setting

private:
    bool playing = false;
    static constexpr double heldT = 1e300;
    double pos = 0, nextT = 0;
    double first = 0;     // where it was started (or put)
    bool wrapped = false; // it has jumped back since
};
} // namespace bb::engine
