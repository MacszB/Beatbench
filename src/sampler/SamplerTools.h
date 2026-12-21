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
int slicePattern (juce::var& project, const juce::var& channel, SampleStore& store = SampleStore::shared());
} // namespace bb::sampler
