#pragma once

#include "assistant/HelperStyles.h"
#include "mix/Finish.h"

#include <atomic>
#include <functional>
#include <vector>

// What a recording feels like: its tempo, swing, key, how the chords move, roughly when the drums hit, how bright and
// how bass-heavy it is and where it grows, worked out on this computer. Estimates: enough for something new with that
// feel, not a transcription. The recording itself isn't kept.
namespace bb::assistant
{
struct SongFeel
{
    juce::String name;       // the file's, or empty
    double seconds = 0;
    double bpm = 0;          // 0: no steady beat found
    bool sure = false;       // the beat is clear
    double swing = 0;        // the project's swing, 0 .. 0.6
    int key = -1;            // -1: none found
    bool minor = true;
    bool keySure = false;
    std::vector<int> chords; // degrees of the key, one for each bar of a repeating phrase
    juce::String kick, snare, hat; // 16 steps; empty: not clear
    double low = 0, bright = 0; // how much of the sound is below 120 Hz and above 4 kHz: 0 .. 1
    double busy = 0;         // onsets for each beat
    std::vector<float> energy; // for every 4 bars, 0 .. 1
    juce::String genre;      // the style of the table it's closest to
    mix::Sound sound;        // its tone, and its loudness (only from a file: what the PC plays may be turned down)
    juce::StringArray shape; // "starts quietly", "gets big at 0:32" ...

    bool valid() const { return bpm > 0 || key >= 0; }
    Style style (const Style* sounds = nullptr) const; // to make something with that feel; whose sounds, when not the genre's
    juce::String about() const; // in words
};

// "01 - Artist - Title (Official Video)" -> "Artist - Title"
juce::String songName (const juce::String& fileName);

// `stop` ends it early (an empty result). A few seconds of work for a whole song: not for the message thread.
SongFeel songFeel (const std::vector<std::vector<float>>& channels, double sampleRate, const juce::String& name = {}, const std::atomic<bool>* stop = nullptr);
} // namespace bb::assistant
