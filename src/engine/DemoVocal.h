#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// vocals.js B.demoVocal: a synthesized, slightly out-of-tune 'aah-ooh' line in the song's key (a sawtooth
// through four vowel formants, with breath noise before each note), to try auto-tune and the voice
// changer on. Mono at `sampleRate`, peak .7.
namespace bb::engine
{
std::vector<float> demoVocal (const juce::var& project, double sampleRate = 44100);
}
