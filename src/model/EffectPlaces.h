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
// Every slot has an id of its own (a cloned channel brings copies); true: something was changed
bool ownEffectIds (juce::var& S);
} // namespace bb::model
