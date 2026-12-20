#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

// MP3 export through LAME. libmp3lame.dll is loaded at run time from beside the program (it ships
// unmodified as its own file, so it can be swapped: LGPL), so a missing DLL is an error, not a crash.
namespace bb::io
{
// The LAME version of the loaded DLL, or empty when it can't be loaded.
juce::String lameVersion();

// Writes constant-bitrate joint-stereo MP3 with a LAME info tag (gapless playback).
juce::Result writeMp3 (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate, int kbps);
} // namespace bb::io
