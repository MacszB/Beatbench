#pragma once

#include "assistant/Helper.h"
#include "assistant/HelperEdits.h"

#include <functional>
#include <optional>

// The built-in helper's words (Beatbench Native; the web app's helper only has the makers and the tours in
// Helper.cpp): commands that change the project ("mute the kick and pan the hats right"), answers about the
// project, music terms and mixing advice, and a second look at misspelt words.
namespace bb::assistant
{
// the message without "hey, can you please ..." and with numbers as digits
juce::String cleaned (const juce::String& question);
bool isQuestion (const juce::String& cleanedText);
// facts about the project, the sounds there are, what a word means, what to try
std::optional<LocalReply> answerFor (const juce::String& cleanedText, const juce::var& project);
// what the music words in a text mean, in the order they come
juce::StringArray explanations (const juce::String& text);
// One or more commands; `make` writes a beat, chords and so on for a part that asks for one.
struct Told // what a message is told besides its words
{
    std::function<std::optional<LocalReply> (const juce::String&, const juce::var& project)> make;
    const Writer& writer;
    std::vector<juce::String>& about;       // in: the channels the last message was about; out: this one's
    std::optional<words::Targets> instead;  // "do the same for the bass"
    bool whole = false;                     // one thing to write, not several commands
    std::vector<juce::String>* group = nullptr; // the channels added last, one after the other: "them"
    bool* fresh = nullptr;                  // nothing was added yet in this message
};
std::optional<LocalReply> commandFor (const juce::String& cleanedText, const juce::var& project, Told told);
// nothing understood it, but it names a channel: what can be said about that one
std::optional<LocalReply> suggestionsFor (const juce::String& cleanedText, const juce::var& project);
// unknown words close to a known one, spelt as that
juce::String respelled (const juce::String& text, const juce::var& project);
// Only words it knows as ordinary or musical ones, no name
bool ordinary (const juce::String& text);
} // namespace bb::assistant
