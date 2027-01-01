#pragma once

#include "model/JsValue.h"

#include <vector>

// A channel's own mix in one pattern: the same lead with other levels, EQ, sends, sidechain and plug-in effects there.
// Kept as pattern.mix[channel id], with the keys a channel's mix has. Its strip is called "<channel>@<pattern>"; a channel
// without one there is mixed the same in every pattern, on the strip with its own id.
namespace bb::model
{
const juce::StringArray& mixKeys(); // vol, pan, rev, dly, eq, drv, wid, tone, duck, fx
bool isMixKey (const juce::String& key);
juce::String channelOfStrip (const juce::String& strip); // "a@b" -> "a"
bool canOwnMix (const juce::var& channel);               // (takes are in the song, not in a pattern)

juce::String stripIn (const juce::var& S, const juce::String& channel, const juce::var& pattern); // the strip it is heard on there
juce::String stripIn (const juce::var& S, const juce::String& channel);                           // in the open pattern
juce::var mixOf (const juce::var& S, const juce::String& strip); // what holds a strip's mix: a channel, a pattern's own mix, or (master) the song
juce::String stripName (const juce::var& S, const juce::String& strip); // "Lead", "Lead in Verse", "Master"

struct MixStrip { juce::String id; juce::var channel, mix; };
std::vector<MixStrip> mixStrips (const juce::var& S); // the channels' strips in the rack's order, then the patterns' own

void setOwnMix (juce::var& S, const juce::String& channel, const juce::String& pattern, bool own); // it starts as the shared one is

// The project as the engine plays it: every own mix is a channel of its own, with that pattern's notes. S itself if there are none.
juce::var forEngine (const juce::var& S);

// A copy of S for when only a knob moved: everything is copied except the patterns' notes and steps, which are those of `before`
// (an earlier copy). A whole copy when the patterns aren't the same ones.
juce::var copyKeepingNotes (const juce::var& S, const juce::var& before);
} // namespace bb::model
