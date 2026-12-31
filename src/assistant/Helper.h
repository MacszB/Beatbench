#pragma once

#include "assistant/SongFeel.h"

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
// Commands in the helper's own words ("turn up the kick", "tempo 90"), one after another: how the offline AI does things.
// Those it can't carry out are left out, and `missed` lists them.
LocalReply carryOut (const juce::StringArray& commands, const juce::var& project, juce::Random& random, juce::StringArray* missed = nullptr);
// It has listened to a song: what it says about it. "Make a beat like it" and "yes" work from then on.
juce::String heard (const SongFeel& f);
const std::optional<SongFeel>& lastHeard(); // the song it listened to last
// A link to a song on YouTube, Spotify and the like (they can't be downloaded from: listen instead).
bool isSongLink (const juce::String& text);
bool aboutListening (const juce::String& text); // asks it to listen to a song, or is such a link
// one request the helper is surer of than a small AI model: a kind of music or an artist to make a beat like, notes to split
bool helperKnows (const juce::String& text, const juce::var& project);
bool aboutFreePlugins (const juce::String& text); // asks which plug-ins to use or get
// The Graph window is in front, so "make it sadder" is about its equations; shown: those equations (nothing: it is closed).
void lookingAt (bool graphInFront, const juce::var& shown);
void forgetTalk(); // a new conversation: "it", "again" and "a bit more" mean nothing yet
} // namespace bb::assistant
