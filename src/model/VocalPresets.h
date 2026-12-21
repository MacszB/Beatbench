#pragma once

#include <juce_core/juce_core.h>

#include <optional>

// vocals.js PRESETS / B.vocalPresetInto: a preset sets the voice (tuning style, voice changer,
// harmonies); the key, the notes and noise clean-up stay as they are.
namespace bb::model
{
const juce::Array<juce::var>& vocalPresets(); // built in: {cat, name, tune, fx, harm?}
void vocalPresetInto (juce::var& channel, const juce::var& preset);
// The voice changer's switch (native: the Voice tab's "Voice changer on"): the effects that change the
// voice (vocals.js VOICE_FX) act only while it is on. fx.on missing (older projects): on.
const juce::StringArray& voiceFxKeys();
bool voiceChangerOn (const juce::var& vox);
// the fx as they act: with the switch off, the voice effects are 0 (compressor, de-esser, air and tone stay)
juce::var effectiveFx (const juce::var& vox);
// allPresets: the built-in ones, then yours (Settings' vocPresets: {name, tune, fx, harm}, cat "Mine")
juce::Array<juce::var> allVocalPresets (const juce::var& mine);
// B.mkVocal: a new vocal track as Settings say (New vocal tracks: preset, noise cancel)
void newVocalDefaults (juce::var& channel, const juce::String& presetName, bool clean, const juce::var& mine);
// savePreset: this track's voice as a preset of yours (the key, scale and notes are left out); returns
// the new list of yours, or nothing when a built-in preset has that name
std::optional<juce::Array<juce::var>> saveVocalPreset (const juce::var& channel, const juce::String& name, const juce::var& mine);
} // namespace bb::model
