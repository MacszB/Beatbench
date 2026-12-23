#pragma once

#include "sampler/SampleStore.h"

#include <juce_core/juce_core.h>

#include <optional>

// The sampler window's tools (samples.js): zero crossings, silence trimming, the sample's note,
// hits for chopping, and the slices written into a pattern. `smp` is a channel's smp object.
namespace bb::sampler
{
// the view a channel's smp plays (forwards or reversed)
std::shared_ptr<const Sample> viewOf (const juce::var& smp, SampleStore& store = SampleStore::shared());

double zeroCrossing (const Sample& v, double frac, double ms = 3);                    // B.smpZero
std::optional<std::pair<double, double>> soundBounds (const Sample& v, double db = -50); // B.smpBounds
struct Root { int root = 60, fine = 0; double conf = 0; };
std::optional<Root> detectRoot (const Sample& v, double s, double e);                   // B.smpDetectRoot
std::vector<double> onsets (const Sample& v, double s, double e, double sens = .5);     // B.smpOnsets
// B.smpAutoSlice: cut points for the chop settings (sets smp.sl.pts and returns them)
std::vector<double> autoSlice (juce::var& smp, double bpm, SampleStore& store = SampleStore::shared());
// samples.js colorOf: a sample's colour from its name
juce::String sampleColour (const juce::String& name);
// B.setSample: a sample on a channel (it becomes a sampler). keep: a sampler keeps its settings (the
// part, loop, fades and slices start over); root: the sample's note when known.
void setSample (juce::var& channel, const juce::String& sid, const juce::String& name, bool keep, std::optional<int> root = {}, bool colour = true,
                double bpm = 120, SampleStore& store = SampleStore::shared());
// B.smpSlicePattern: the slices into the current pattern's notes for this channel; returns how many
// a slice's own pitch in semitones (0: as it is)
double slicePitch (const juce::var& smp, int slice);
void setSlicePitch (juce::var& smp, int slice, double semitones);
int slicePattern (juce::var& project, const juce::var& channel, SampleStore& store = SampleStore::shared());

// A sampler channel's edit as audio (native): the part that plays (or one slice of it) with its fades,
// direction, level, tuning, fit to the tempo and filter, exactly as long as it is. Waits for a stretch
// that is still being made. Empty: there is nothing to play.
struct EditAudio
{
    std::vector<std::vector<float>> channels;
    double sampleRate = 44100;
    double a = 0, b = 1, la = 0, lb = 1, rate = 1; // the part and the loop in the buffer it came from (seconds)
    float peak = 0;
};
EditAudio renderEdit (const juce::var& channel, double bpm, std::optional<int> slice = {}, SampleStore& store = SampleStore::shared());

// "Save to a new channel": the edit kept as a sound of its own, and the settings with which a channel
// playing it sounds the same (the envelope, loop, slices and "cut itself" stay settings; everything that
// is in the new sound now is back at its default, the channel's tune too).
struct SavedEdit
{
    juce::String sid;
    juce::var smp;
    double seconds = 0;
    int channels = 1;
};
std::optional<SavedEdit> saveEdit (const juce::var& channel, double bpm, const juce::String& name, SampleStore& store = SampleStore::shared());
} // namespace bb::sampler
