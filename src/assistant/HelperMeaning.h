#pragma once

#include "assistant/Helper.h"

#include <optional>

// What a sentence means, however it is put: "the kick gets lost as soon as the bass comes in" is a wish for a louder
// kick. It looks at who a sentence is about, what is said about them, and whether it asks, complains or wants to know,
// and says it again in the plain words HelperCommands understands.
namespace bb::assistant
{
struct Meaning
{
    juce::StringArray commands; // "make the kick louder", one thing each, in order
    LocalReply direct;          // or what to do and say
    bool any() const { return ! commands.isEmpty() || direct.say.isNotEmpty(); }
};
Meaning meaningOf (const juce::String& message, const juce::var& project);

// What people call the sounds, as the helper's own words: "the tune" is the melody, "the ticky thing" the hats.
juce::String withoutNicknames (const juce::String& message, const juce::var& project);

// It asks for something to be made: "write", "give me a beat". A sentence that only mentions drums doesn't.
bool asksToMake (const juce::String& message);
// It wants to know something, and nothing changed ("why is that?", "what's the difference?").
bool wantsToKnow (const juce::String& message);
} // namespace bb::assistant
