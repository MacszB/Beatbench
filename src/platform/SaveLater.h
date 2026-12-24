#pragma once

#include <juce_core/juce_core.h>

#include <functional>

// Saving in the background. Writing a small file can take half a second when an antivirus or the search indexer has it
// open (JUCE waits and tries again), and the window mustn't stand still for that. Of several saves of the same file that
// wait, only the newest is written.
namespace bb::platform
{
void saveLater (const juce::File& file, const juce::String& text);
void saveLater (const juce::String& what, std::function<void()> job); // other work on files; `what`: as the file is above
void finishSaves(); // before reading such a file again, and before the program ends
} // namespace bb::platform
