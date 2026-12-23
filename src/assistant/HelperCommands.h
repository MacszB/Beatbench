#pragma once

#include "assistant/Helper.h"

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
// One or more commands; `make` writes a beat, chords and so on for a part that asks for one.
std::optional<LocalReply> commandFor (const juce::String& cleanedText, const juce::var& project, const std::function<std::optional<LocalReply> (const juce::String&)>& make);
// unknown words close to a known one, spelt as that
juce::String respelled (const juce::String& text, const juce::var& project);
} // namespace bb::assistant
