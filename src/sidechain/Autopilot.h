#pragma once

#include <juce_core/juce_core.h>

#include <map>

// The sidechain's autopilot (sidechain.js ascAutopilot): listens to the kick and to every channel on its
// own, then sets the curve, length, split and each channel's depth; anything set by hand is left alone
// (S.asc.ap.locks). Runs on the message thread (it renders each part at 22 kHz).
namespace bb::sidechain
{
struct AutopilotResult
{
    bool ran = false;
    juce::String kickName, message;
    double punch = 0, tail = 0, f0 = 0;
    int len = 0, split = 0, depths = 0;
    bool curve = false;
    std::map<juce::String, juce::String> why; // channel id -> why its depth
};
// changes S.asc in place (commit first)
AutopilotResult run (juce::var& project);
// what the autopilot listens to: when this changes, it runs again
juce::String signature (const juce::var& project);
// B.ascSongDepth: an automation lane for the depth that follows how busy the song is
juce::String songDepth (juce::var& project, bool& ok);
} // namespace bb::sidechain
