#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// Reading audio files for import (samples.js decode): WAV, AIFF, FLAC and Ogg through JUCE; MP3,
// M4A/AAC, MP4, WMA and the rest through Windows Media Foundation. Up to two channels, at the file's
// own sample rate (the sampler resamples as it plays).
namespace bb::io
{
struct DecodedAudio
{
    std::vector<std::vector<float>> channels;
    double sampleRate = 0;
    double seconds() const noexcept { return channels.empty() || sampleRate <= 0 ? 0 : channels[0].size() / sampleRate; }
};

// samples.js AUDIO_RE / B.isAudioFile
bool isAudioFile (const juce::File& file);

// maxSeconds: files longer than this are refused (the smpMax setting); 0 for no limit.
juce::Result decodeAudioFile (const juce::File& file, DecodedAudio& out, double maxSeconds = 0);

// samples.js fileName: the name a sound gets from its file
juce::String soundNameFor (const juce::File& file);
} // namespace bb::io
