#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace bb::platform
{
// Decodes any audio file Windows can play (MP3, AAC/M4A, WMA, ...) to float samples, at most two
// channels, at the file's sample rate. maxSeconds > 0 refuses longer files.
juce::Result decodeWithMediaFoundation (const juce::File& file, std::vector<std::vector<float>>& channels, double& sampleRate, double maxSeconds);
} // namespace bb::platform
