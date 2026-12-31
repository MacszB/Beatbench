#pragma once

#include "model/JsValue.h"

// One plug-in effect in several places: a channel's `fx` or the song's `masterFx` holds slots {uid, id, name, state, bypass}.
// The slots of one effect share a `group`; with `linked` they also share their settings.
namespace bb::model
{
juce::var effectList (const juce::var& S, const juce::String& strip); // strip: a channel's id or "master"
void addEffectTo (juce::var& S, const juce::String& strip, const juce::var& slot);
juce::var effectSlot (const juce::var& S, const juce::String& uid);
struct EffectPlace { juce::String strip, uid; };
std::vector<EffectPlace> effectPlaces (const juce::var& S, const juce::String& uid); // where this effect is, the slot itself too
// It plays on these strips and no others: it is copied to the new ones as it is set now
void placeEffect (juce::var& S, const juce::String& uid, const juce::StringArray& strips, bool linked);

// What an effect affects, as people think of it: sounds and patterns, not strips
enum class EffectScope { song, everyPattern, thisPattern, several };
struct EffectAffects
{
    EffectScope scope = EffectScope::song;
    juce::StringArray channels; // the sounds it is on (none: the whole song)
    bool song = false;          // on the whole song too
};
EffectAffects effectAffects (const juce::var& S, const juce::String& uid);
juce::String affectsText (const juce::var& S, const juce::String& uid); // "only Lead", "only Lead, in Verse", "Lead and Pad", "the whole song"
// everyPattern and thisPattern: channels[0]; the pattern: the open one if none is given. Returns the effect's id (it stays unless its strip had to go)
juce::String setEffectScope (juce::var& S, const juce::String& uid, EffectScope scope, const juce::StringArray& channels, bool linked, const juce::String& pattern = {});
// Every slot has an id of its own (a cloned channel brings copies); true: something was changed
bool ownEffectIds (juce::var& S);
} // namespace bb::model
