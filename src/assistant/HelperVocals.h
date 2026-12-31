#pragma once

#include "assistant/Helper.h"

// "Make a vocal that says lose control", "say drop the bass in a deep voice", "open the AI vocals": typed words made into a
// vocal (vocals/AiVocal).
namespace bb::assistant
{
std::optional<LocalReply> vocalWords (const juce::String& question); // none: it's about something else
} // namespace bb::assistant
