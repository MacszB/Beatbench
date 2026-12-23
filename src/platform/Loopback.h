#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <vector>

// Hears what the PC is playing (a song in the browser), kept in memory only. Where Windows can (10 version 2004 and
// later), Beatbench's own sound is left out, so work can go on meanwhile.
namespace bb::platform
{
struct Heard
{
    std::vector<std::vector<float>> channels;
    double sampleRate = 48000;
    juce::String error; // why nothing could be heard
    bool withoutUs = false; // our own sound was left out
};

// Blocks until it has `seconds` of sound, or nothing has played for `patience` seconds, or `stop`. Not for the message
// thread. `progress`: the seconds of sound so far, now and then.
Heard hearPc (double seconds, double patience, const std::atomic<bool>& stop, const std::function<void (double)>& progress);
} // namespace bb::platform
