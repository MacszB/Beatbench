#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace bb::io
{
// Writes `buffer` to a WAV file (16, 24 or 32-bit), replacing any existing file.
juce::Result writeWav (const juce::File& file,
                       const juce::AudioBuffer<float>& buffer,
                       double sampleRate,
                       int bitsPerSample = 24);
} // namespace bb::io
