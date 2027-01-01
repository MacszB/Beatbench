#pragma once

#include "assistant/Helper.h"
#include "assistant/HelperStyles.h"
#include "assistant/HelperWords.h"
#include "vocals/Perform.h"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

// The built-in helper's hands on what is already there: "change the lead up", "make the ending different",
// "fewer hats", "a roll at the end", "make it sadder", "turn it into drill", "arrange it into a song".
namespace bb::assistant
{
// a genre's drums
struct Groove
{
    juce::String name, tag;
    double bpm = 120, swing = 0;
    std::vector<std::pair<juce::String, juce::String>> parts; // sound, steps
};
// what kind of beat a message asks for, with the drums, rhythms and chords of that style: for the graph
struct BeatIdea
{
    juce::String name;     // "UK drill", "Drake style"
    bool named = false;    // a style, an artist or a mood was said; otherwise it's any style
    bool moodOnly = false; // only a mood ("something sad")
    bool tempoSaid = false;
    double bpm = 120;
    std::vector<std::pair<juce::String, juce::String>> drums; // role, steps
    juce::String bass, chords, lead; // their rhythms
    Style style;
    std::optional<std::pair<int, juce::String>> key; // "in F minor"
};
BeatIdea beatIdea (const juce::String& text, juce::Random& random, const juce::String& notThis = {});
// what Helper.cpp writes for the edits
struct Writer
{
    juce::Random& rnd;
    std::function<juce::Array<juce::var> (const juce::String& kind, const juce::String& words, const juce::var& project, int steps)> notes; // "melody", "chords", "bass" or "arp"
    std::vector<juce::String>& tried; // sounds that "another one" shouldn't bring back
    std::function<std::optional<Groove> (const juce::String& words)> groove; // the genre named; any groove for an empty text
};

struct Key
{
    int root = 9;
    juce::String scale = "minor";
    bool known = false; // set in the project, or heard in its notes
};
Key songKey (const juce::var& project);
voice::Feel songFeel (const juce::var& project); // for a vocal performed to it

// one part of a message; false: it's about something else
bool editCommand (const juce::String& lowerCase, const juce::String& raw, words::Context& cx, words::Reply& r, const Writer& w);
bool songCommand (const juce::String& lowerCase, words::Context& cx, words::Reply& r, const Writer& w);
// "what notes is the lead playing?", "which sound is the kick?"
// "split the lead into 4" (each note), "a rhythmic synth that plays the same chords"
std::optional<LocalReply> noteRequest (const juce::String& lowerCase, const juce::var& project);
std::optional<LocalReply> partAnswer (const juce::String& lowerCase, const juce::var& project);
} // namespace bb::assistant
