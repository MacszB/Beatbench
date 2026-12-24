#pragma once

#include "assistant/HelperStyles.h"

// The map of music: base styles, the many subgenres and scenes built on them, and the artists known for each.
// Written in data/music (see its README), checked and put together by tools/make-music.py.
namespace bb::assistant
{
struct MusicName
{
    juce::String name;    // "Nettspend", "sample drill"
    juce::String kind;    // what it's a kind of, in words: "jerk"
    juce::String about;   // a genre's own line
    bool artist = false;
    bool common = false;  // an ordinary word too ("future", "bounce"): only where it can't mean that
    Style style;          // complete
    int start = 0, length = 0; // where in the text
    bool guessed = false; // spelled a little differently
};
// The kind of music or the artist a text names as what the music should be like, or asks about.
std::optional<MusicName> musicNamed (const juce::String& text);
// By its exact name
std::optional<MusicName> musicCalled (const juce::String& name, bool artistsOnly);
// "make a zxcvb type beat": the name, when it is nothing known and no ordinary description either
juce::String unknownName (const juce::String& text);

struct MusicCount { int styles = 0, genres = 0, artists = 0; };
MusicCount musicCount();
const std::vector<Style>& mapStyles(); // the base styles
} // namespace bb::assistant
