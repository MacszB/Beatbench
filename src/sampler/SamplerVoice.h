#pragma once

#include "engine/VoiceGraph.h"
#include "sampler/SampleStore.h"

#include <juce_core/juce_core.h>

#include <map>
#include <optional>

// A sampler channel's note (audio.js smpTrig with samples.js smpPlay): the sample (or one slice of
// it) at a speed for the note, through fades, an envelope, a filter and the channel's tone, into the
// channel's strip. A stereo sample plays as two mono graphs, one per side.
namespace bb::sampler
{
// samples.js smpPlay: everything one note needs (nullopt: no sample, or it is missing).
struct Play
{
    std::vector<std::shared_ptr<const dsp::AudioData>> channels; // mono, 1 or 2
    double D = 0; // the buffer's length in seconds
    double a = 0, b = 0, la = 0, lb = 0;
    bool loop = false;
    double fi = 0, fo = 0, amp = 1, fine = 0, rate0 = 1, k = 1;
    int root = 60;
    struct Env { bool on = false; double a = 0, d = .3, s = 1, r = .15; } env;
    bool cut = false;
    std::optional<std::pair<dsp::Biquad::Type, std::pair<double, double>>> filter; // type, (frequency, Q)
    std::vector<std::pair<double, double>> slices; // seconds
    // a slice with a pitch of its own: semitones, and (when it keeps its length) its own stretched sound
    struct Pitched { double semis = 0; std::vector<std::shared_ptr<const dsp::AudioData>> channels; double D = 0; };
    std::map<int, Pitched> pitched;
};
std::optional<Play> smpPlay (const juce::var& channel, double bpm, SampleStore& store = SampleStore::shared());

// B.smpFitBeats: how many beats the part is fitted to at the tempo (0: not fitted)
double fitBeats (const juce::var& smp, double regionSeconds, double bpm);

// The loudest point between two positions (0..1) of the sample, as samples.js peakIn.
double peakIn (const Sample& s, double a, double b);

struct NoteOptions
{
    std::optional<double> from; // a position in the sample to start at (0..1), the sampler window's click
    double max = 0;             // longest it may sound (0: no limit), auditions
    bool hold = false, solo = false;
    bool whole = false; // the whole part, also when it is chopped (Play in the sampler window)
    // for saving: the part (or, with a pitch, that slice) once through, with everything that changes the sound
    // itself; how notes play it (the envelope, looping, the channel's tone) is left out
    bool print = false;
};

struct SamplerNote
{
    std::vector<std::unique_ptr<engine::VoiceGraph>> graphs; // one per side: [both] or [left, right]
    double t = 0, end = 0, rate = 1, a = 0, b = 0, la = 0, lb = 0, D = 0;
    double p0 = 0, p1 = 1; // the part of the sample (0..1) the buffer holds
    bool loop = false, cut = false;
    engine::VoiceGraph::NodeId src = -1, ck = -1;
};

// smpTrig: builds the note, or nothing when the channel has no playable sample (or the note has no
// slice). `tone`: the channel's tone at this moment (automation), else its own.
std::optional<SamplerNote> makeNote (const juce::var& channel, double t, std::optional<double> pitch, double duration, double velocity, double bend,
                                     std::optional<double> tone, double now, double sampleRate, double bpm, const NoteOptions& o = {},
                                     SampleStore& store = SampleStore::shared());

// Where a rendered note is in its sample (for the sampler window's playheads).
struct NoteInfo
{
    double t = 0, end = 0, rate = 1, a = 0, b = 0, la = 0, lb = 0, D = 1;
    bool loop = false;
    double p0 = 0, p1 = 1;
    std::vector<NoteInfo> parts {}; // slices with pitches of their own, one after another
    // the position (0..1 of the sample) `seconds` after the note starts, or -1 when it is not sounding
    double positionAt (double seconds) const
    {
        for (auto& p : parts)
            if (const double at = p.positionAt (seconds + t - p.t); at >= 0)
                return at;
        if (! parts.empty())
            return -1;
        if (seconds < 0 || seconds > end - t)
            return -1;
        double x = a + seconds * rate;
        if (loop && x > lb)
            x = la + std::fmod (x - la, std::max (1e-3, lb - la));
        return x <= b ? p0 + x / D * (p1 - p0) : -1;
    }
};

// where the note would be, without rendering it
std::optional<NoteInfo> noteInfo (const juce::var& channel, std::optional<double> pitch, double duration, double sampleRate, double bpm, const NoteOptions& o = {},
                                  SampleStore& store = SampleStore::shared());

// One note rendered on its own (no mixer), for auditions and previews: stereo at `sampleRate`.
std::pair<std::vector<float>, std::vector<float>> renderNote (const juce::var& channel, std::optional<double> pitch, double duration, double velocity,
                                                              double sampleRate, double bpm, const NoteOptions& o = {}, SampleStore& store = SampleStore::shared(),
                                                              NoteInfo* info = nullptr);

// "cut itself" and Stop: fade a sounding note out quickly from `at` (audio.js fadeOut / the cut ramp).
void cutNote (SamplerNote& note, double at, bool stopFade);
} // namespace bb::sampler
