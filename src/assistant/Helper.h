#pragma once

#include <juce_core/juce_core.h>

// The built-in helper (assistant.js local / localCore): answers without an AI provider. Keyword rules
// make beats (from the grooves), chord progressions, bass lines, melodies and tempo changes; the NAV
// table answers "where is ..." with a guided tour.
namespace bb::assistant
{
struct LocalReply
{
    juce::String say;
    juce::Array<juce::var> actions;
};
LocalReply local (const juce::String& question, const juce::var& project, juce::Random& random);
void forgetTalk(); // a new conversation: "it", "again" and "a bit more" mean nothing yet
} // namespace bb::assistant
