#pragma once

#include "dsp/Loudness.h"
#include "engine/PluginVoice.h"
#include "engine/PluginFx.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

// Makes a song sound finished: it renders the song, listens to every channel, sets their balance, then works out the
// master (tone and loudness). Everything it does is an ordinary setting the user can change or undo.
namespace bb::mix
{
// how a finished song sounds: its loudness and how bass, mids and treble relate
struct Sound
{
    double lufs = -100, peakDb = -180, side = 0;
    std::array<double, dsp::LoudnessMeter::bandCount> bands {}; // dB of the power in each octave
    bool valid() const { return lufs > -60; }
};
Sound measure (const std::vector<float>& left, const std::vector<float>& right, double sampleRate, const std::atomic<bool>* stop = nullptr, bool truePeaks = true);

struct Goal
{
    bool balance = true;           // the channels' volumes, EQ, places and room
    bool master = true;            // tone and loudness of the whole
    double lufs = -9;              // how loud: -14 streaming, -9 loud, -7.5 very loud
    std::optional<Sound> like;     // sound like this song instead: its tone, and its loudness when that is known
    juce::String likeName;
    juce::String genre;            // a style's tag ("trap"), or empty: worked out from the song
};
struct Result
{
    juce::String problem;          // why nothing was done, or empty
    juce::var changes;             // for apply()
    juce::var was;                 // the same settings as they were
    juce::StringArray said;        // what it did, in words
    Sound before, after;
};
// A copy of the project, the plug-ins made for a 44.1 kHz render. Not for the message thread: as long as two exports.
Result finish (const juce::var& project, const Goal& goal, std::shared_ptr<const engine::PluginVoices> plugins = {}, std::shared_ptr<const engine::FxChains> fx = {},
               const std::atomic<bool>* stop = nullptr, const std::function<void (double, const juce::String&)>& progress = {});
constexpr double renderRate = 44100;
// puts `changes` (or `was`) into the project; channels that are gone are left out
void apply (juce::var& project, const juce::var& changes);
juce::var current (const juce::var& project, const juce::var& changes);      // the same settings as they are now
bool isApplied (const juce::var& project, const juce::var& changes);
// the tone finished songs of a genre have on average (dB in each octave; the level doesn't matter)
std::array<double, dsp::LoudnessMeter::bandCount> usualTone (const juce::String& genre);
juce::String genreOf (const juce::var& project); // from its tempo and sounds: "trap", "house" ..., or empty
juce::String loudnessText (double lufs);         // "-9.8 LUFS"
} // namespace bb::mix
