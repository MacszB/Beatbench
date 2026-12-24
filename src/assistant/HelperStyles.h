#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <utility>
#include <vector>

// What makes a kind of music sound and feel the way it does: its tempo, drum patterns, chord movement, the way the
// parts are played, and which sounds of the library fit. For each genre, and for well-known artists and songs on top
// of their genre. General traits only: nobody's melodies, lyrics or recordings.
namespace bb::assistant
{
struct Style
{
    juce::String id, name;     // "travis scott", "Travis Scott"; a genre's id is its groove's tag
    juce::String genre;        // an artist's: what they build on
    juce::String kind;         // the same in more detail, from the map of music ("jerk"); may be empty
    double lo = 0, hi = 0;     // tempo; 0: the groove's
    double swing = -1;         // -1: the groove's
    juce::String scale;        // "minor", "major", "dorian" ...; empty: no preference
    int key = -1;              // a song's key
    using Parts = std::vector<std::pair<juce::String, juce::String>>;
    std::vector<Parts> grooves;                                 // role, steps ("kick", "x---x---"); "bass" is the bass line's rhythm
    std::vector<std::pair<juce::String, juce::StringArray>> sounds; // role, sounds that fit: the drums, "bass", "chords", "lead"
    std::vector<std::vector<int>> chords;                       // degrees of the scale
    juce::String feel;         // how it's played: "offbeat", "pulse", "sevenths", "sparse", "busy", "rolling", "octaves" ...
    juce::String mix;          // "lead reverb .4 delay .2 | chords tone .35"
    juce::String why;          // what to listen for

    juce::StringArray soundsFor (const juce::String& role) const;
};

const std::vector<Style>& genreStyles();
const std::vector<Style>& artistStyles(); // complete: what an artist leaves out is filled in from the genre
const Style* genreStyle (const juce::String& tag);

// The artist or song a text names as an example ("like Travis Scott", "a Drake type beat", "feel like Blinding Lights").
struct Example
{
    Style style;
    juce::String song;  // the song's title, when it's a song
    juce::String rest;  // the text without the name, and with the genre in its place
};
std::optional<Example> exampleIn (const juce::String& text);

// The song it listened to last: "like it", "like that song" and its name are that style from then on (message thread).
std::optional<Style>& heardStyle();

// Good sounds of a category, from every genre: for "add a kick", so it isn't always the plainest one.
juce::StringArray goodSounds (const juce::String& category);

// The role a sound category plays: "Kicks" -> "kick", "808s" -> "bass", "Pads" -> "chords" ...
juce::String roleOf (const juce::String& category);
} // namespace bb::assistant
