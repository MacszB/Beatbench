#pragma once

#include "assistant/Helper.h"

// "Open the graph", "make a hardtekk beat with only math": the musical graph (graph/Graph).
namespace bb::assistant
{
std::optional<LocalReply> graphWords (const juce::String& question); // none: it's about something else
} // namespace bb::assistant
