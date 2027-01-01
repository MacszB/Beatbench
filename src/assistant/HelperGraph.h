#pragma once

#include "assistant/Helper.h"
#include "graph/Graph.h"

// The built-in helper and the musical graph (graph/Graph): "make a sad melody with equations", "make line 2 faster",
// "what does line 1 do", "change line 3 to 12 + 7sin(pi x)". It reads the graph there is and answers with the changed one.
namespace bb::assistant
{
std::optional<LocalReply> graphWords (const juce::String& question, const juce::var& project, juce::Random& random); // none: it's about something else
LocalReply graphBeat (const juce::String& style, const juce::var& project, juce::Random& random); // a whole beat of a style, an artist or a mood
graph::Tune tuneOf (const juce::var& project); // its tempo and key
} // namespace bb::assistant
