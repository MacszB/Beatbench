#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

// MIDI learn (plan: Live MIDI input and routing > MIDI learn): a knob, fader or button on a controller
// drives an on-screen control. Mappings are global (kept in the settings, "midiMaps"), so a controller
// works in every project: channels are addressed by their insert number, not their id.
//
// Targets: "ch<N>.<k>" with k one of vol pan tone rev dly drv wid eq0 eq1 eq2 mute solo; "master.vol",
// "master.wid", "asc.amt", "tempo"; and the buttons "play", "stop", "record".
namespace bb::midi
{
struct Mapping
{
    juce::String device;   // the device's name ("" = any)
    int channel = 0;       // 1-16, 0 = any
    bool note = false;     // a note (a pad or key) rather than a CC
    int number = 0;        // the CC or note number
    juce::String target;
    juce::String mode;     // abs, rel (endless encoders), toggle, momentary
    // soft takeover (not saved): the hardware's last value, and whether it has caught the parameter
    double last = -1;
    bool caught = false;
};

juce::var toVar (const std::vector<Mapping>& maps);
std::vector<Mapping> fromVar (const juce::var& list);

bool isButton (const juce::String& target);     // play stop record, mute and solo
bool isTransport (const juce::String& target);  // play stop record
juce::String label (const juce::var& project, const juce::String& target); // "Kick volume", "Tempo"
juce::String sourceText (const Mapping& m);     // "CC 7 on Launchkey", "note C3 on any device"

// a target's value as 0..1 (buttons: 0 or 1); empty when it doesn't exist in this project
std::optional<double> get (const juce::var& project, const juce::String& target);
bool set (juce::var& project, const juce::String& target, double normalized); // false: nothing to set

// A continuous control moved to `value` (0..127). Absolute with soft takeover: the parameter moves
// only once the hardware reaches or passes its current value (so nothing jumps); relative: the CC is
// a signed step (1..63 up, 65..127 down). The new 0..1 value, or empty when it should stay put.
std::optional<double> move (Mapping& m, double current, int value);
} // namespace bb::midi
