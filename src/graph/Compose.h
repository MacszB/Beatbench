#pragma once

#include "graph/Graph.h"

// Writes equations for a kind of melody ("sad", "an arpeggio"), changes the ones there are ("an octave higher", "twice as
// fast") and says in plain words what one does. For the assistant.
namespace bb::graph
{
struct Mood { const char* id; const char* words; }; // words: a regular expression
const std::vector<Mood>& moods();

enum class Part { melody, arpeggio, bass, chords, wave };
struct Wish
{
    Part part = Part::melody;
    juce::String mood; // one of moods(), or empty
};
// The lines for it (chords are three), ready to go at the end of a sheet with `before` lines. It follows the chords the
// sheet has already.
std::vector<Line> compose (const Wish& w, const Sheet& sheet, const Tune& t, juce::Random& random);

// The same equation moved, or sped up; none: it can't be done to this one
std::optional<juce::String> moved (const juce::String& y, double semitones);
juce::String faster (const juce::String& equation, double times);
juce::String limited (const juce::String& y, const juce::String& rule); // only heard where the rule is true

// A line that sounds once, from a beat on ("24 + 6(x - 6) {x >= 6}"), over and over: it starts again as soon as it ends
bool repeat (Line& l, double beats);
// A line that is drawn where it can't be heard (Score::silentPart): its loudness starts over with it, or is full.
void makeAudible (Sheet& s, int line, const Tune& t);

Part partOf (const Score& s, int line);       // what a line is for, going by its curve
bool isDrum (const Score& s, int line);
juce::String describe (const Score& s, int line); // "a bell playing 8 notes a bar, from A3 to E5. Each one fades out. ..."

// {"lines": all of them} or {"change":[{"line":1,"y":...}], "add":[...], "remove":[2]}, title, bars, bpm, k: the sheet with
// these changes. A line is meant by its number or its name.
Sheet changed (const Sheet& now, const juce::var& action);
} // namespace bb::graph
