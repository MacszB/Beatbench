#pragma once

#include <juce_core/juce_core.h>

#include <optional>

// Is there a newer Beatbench? Asks GitHub for the newest release's version. Nothing about the user or their projects
// is sent; it runs only when asked for, or once a start when the setting is on (off by default). See PRIVACY.md.
namespace bb::io
{
inline const char* const releasesPage = "https://github.com/MacszB/Beatbench/releases/latest";

bool newerVersion (const juce::String& candidate, const juce::String& current); // "v0.1.10" is newer than "0.1.9"
std::optional<juce::String> versionIn (const juce::String& releaseJson);         // "0.1.5" from GitHub's answer, or nothing
juce::Result latestVersion (juce::String& version);                              // asks; waits for the answer (not on the message thread)
} // namespace bb::io
