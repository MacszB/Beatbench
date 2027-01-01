#pragma once

#include "model/SoundCatalog.h"

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <vector>

// Finding things in a project by name, and the note helpers the assistant and the built-in helper use
// (core.js findCh, findPat, parseNote, sciName, triad, SCALES, AUTOK, autoName; sounds.js findSound;
// rack.js setDuck).
namespace bb::model
{
juce::var findCh (const juce::var& S, const juce::var& nameOrId);  // id, name, sound id, then a name containing it
juce::var findPat (const juce::var& S, const juce::var& nameOrId); // id, name, then a name containing it
// a sound id: the id itself, or the best search match ("808s: Distorted 808", "dark 808")
juce::String findSound (const juce::var& query, const SoundCatalog& sounds = SoundCatalog::builtIn());
std::optional<int> parseNote (const juce::var& x); // 60, "60", "C4", "F#3", "Bb2"
std::optional<int> keyIndex (const juce::var& k);  // "C".."B" with # or b, as a pitch class
juce::String sciName (int midi);                    // C4 = 60, sharps
const std::vector<juce::String>& noteNames();       // C, C#, D ... B
const std::vector<int>* scaleSteps (const juce::String& scale); // B.SCALES; null for an unknown scale
const std::vector<juce::String>& scaleNames();
std::array<int, 3> triad (const juce::String& scale, int degree); // semitones above the key root
const juce::StringArray& autoKeys();                // B.AUTOK
juce::String paramName (const juce::String& key);   // B.PNAME
juce::String autoName (const juce::var& S, const juce::var& lane);
void setDuck (juce::var& channel, const juce::String& sourceId, std::optional<double> amount, std::optional<double> release);
// Why this channel can't be heard in what plays now (the song, or the open pattern): muted, another one soloed, or nothing of it
// there. Empty when it does play.
juce::String whySilent (const juce::var& S, const juce::String& channel);
} // namespace bb::model
