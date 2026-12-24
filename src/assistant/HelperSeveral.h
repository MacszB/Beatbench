#pragma once

#include "assistant/HelperEdits.h"

#include <optional>
#include <vector>

// The built-in helper's sense for more than one thing at a time: "add 5 different snares and make a pattern for them",
// and long messages that ask for several things one after the other.
namespace bb::assistant
{
// "add 5 different snares", "make a pattern for them", "let them take turns"; false: it's about something else
bool severalCommand (const juce::String& lowerCase, words::Context& cx, words::Reply& r, const Writer& w);
// "add a violin, a trumpet and two pads": all of them, or nothing if one isn't a sound
std::optional<LocalReply> listOfSounds (const juce::String& cleanedText, const juce::var& project, juce::Random& rnd);
// "make a pattern with 5 snares" is adding them and then making the pattern
juce::String withPatternLast (const juce::String& cleanedText);
// The same thing in plainer words: "half a dozen" is 6, "take the reverb off the lead" is "no reverb on the lead"
juce::String plainer (const juce::String& message);
// The requests of a long message, one by one
struct Requests
{
    struct One
    {
        juce::String text;
        bool asked = true; // false: talk around the requests ("he loves piano"), which may still say something
    };
    std::vector<One> list; // empty: it isn't plainly several requests
    juce::String alone;    // what is to stay as it is ("but leave the kick alone")
};
Requests requestsIn (const juce::String& message, const juce::var& project);
} // namespace bb::assistant
