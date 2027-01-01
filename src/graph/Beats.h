#pragma once

#include "graph/Graph.h"

#include <utility>

// A whole beat of any style as equations: its drum patterns, bass, chords and a melody, one line each.
namespace bb::graph
{
struct BeatPlan
{
    juce::String title;
    double bpm = 120;
    int bars = 2;
    std::vector<std::pair<juce::String, juce::String>> drums; // role ("kick", "hat" ...), steps ("x---x---", 16 or 32 of them)
    juce::String bass;        // its rhythm, the same way; empty: a note on every chord
    juce::String chords;      // the same; empty: held
    std::vector<int> roots;   // the chords' root notes, in semitones over the key note: 1, 2 or 4
    juce::String mood;        // of the melody (moods() in Compose.h)
    Sound bassSound = Sound::saw, chordSound = Sound::organ, leadSound = Sound::triangle;
    bool deep = false;        // the bass is an 808: long, with a knock
    bool glide = false;       // and it slides up at the end
    bool sevenths = false;    // four notes in a chord
    bool arpeggio = false;    // instead of a melody
    double hard = .3;         // 0 soft drums, 1 distorted ones
};
std::vector<Line> drumLines (const BeatPlan& p, size_t most, juce::Random& random);
// keep: a melody to go with it, instead of a new one
Sheet beat (const BeatPlan& p, const Tune& t, juce::Random& random, const std::vector<Line>& keep = {});

// "x---x---" as an equation: how long it is since the last hit, in beats
juce::String sinceHit (const juce::String& steps);
} // namespace bb::graph
