#pragma once

#include <juce_core/juce_core.h>

// vocals.js PRESETS / B.vocalPresetInto: a preset sets the voice (tuning style, voice changer,
// harmonies); the key, the notes and noise clean-up stay as they are.
namespace bb::model
{
const juce::Array<juce::var>& vocalPresets(); // built in: {cat, name, tune, fx, harm?}
void vocalPresetInto (juce::var& channel, const juce::var& preset);
} // namespace bb::model
