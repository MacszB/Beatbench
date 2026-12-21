#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <utility>
#include <vector>

// audio.js A.previewPart: a part of a MIDI file heard before it's imported. Each sound gets its own
// strip (out .55, reverb send .08, no delay, tone .6) into the project's master; notes are in seconds
// from the start. Rendered offline (the app plays the result as a clip).
namespace bb::engine
{
struct PartNote
{
    double t = 0, p = 60, d = .2, v = .8, b = 0; // seconds, MIDI pitch, seconds, 0..1, bend (semitones)
};
struct PartVoice
{
    juce::String type;
    std::vector<PartNote> notes;
};
// stereo, `seconds` long; the notes start .06 s in
std::pair<std::vector<float>, std::vector<float>> renderPart (const std::vector<PartVoice>& voices, const juce::var& project, double sampleRate, double seconds);
// the same into l and r (their size is the length), a piece at a time: progress(samples done) after each
// piece; it returns false to stop early
void renderPartInto (const std::vector<PartVoice>& voices, const juce::var& project, double sampleRate, std::vector<float>& l, std::vector<float>& r,
                     const std::function<bool (size_t)>& progress);
} // namespace bb::engine
