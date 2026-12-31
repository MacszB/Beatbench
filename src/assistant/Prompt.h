#pragma once

#include <juce_core/juce_core.h>

#include <vector>

namespace bb::model
{
class SoundLibrary;
}

// What the assistant sends and how its reply is read (assistant.js RULES, summary, RES_CUE, buildInput,
// split, parseActs). Every provider gets the same conversation and returns text that may end in an
// ```actions block.
namespace bb::assistant
{
struct Message
{
    juce::String role; // "user" or "assistant"
    juce::String content;
};

// the app's side of the summary: what isn't in the project
struct UiInfo
{
    juce::String frontWindow;
    juce::StringArray openWindows;
    bool metronome = false;
    const model::SoundLibrary* library = nullptr;
    juce::var graph; // the equations in the Graph window, when it is open
};

juce::String rules();                                        // the system prompt, the sound catalogue filled in
juce::var summary (const juce::var& project, const UiInfo&); // PROJECT RIGHT NOW
bool researchCue (const juce::String& text);                 // RES_CUE: names an artist, song or style
// mode: "research", "memory" (no web search) or empty; replyLen: short, normal or long
std::vector<Message> buildInput (const juce::String& text, const juce::String& mode, const std::vector<Message>& history, const juce::String& replyLen,
                                 const juce::var& project, const UiInfo&);
// a model tier for the message: "default" for making things or research, "quick" for questions
juce::String tierFor (const juce::String& text, bool research);

struct Split
{
    juce::String say; // for the user
    juce::String raw; // the action block, if any
    bool hasActions = false;
};
Split split (const juce::String& text);
juce::Array<juce::var> parseActs (const juce::String& raw);
} // namespace bb::assistant
