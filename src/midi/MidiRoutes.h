#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// Live MIDI routing (plan: Live MIDI input and routing). A route takes notes from an input device on
// a MIDI channel (or any) in a key range, moves them by a transpose, shapes their velocity, and plays
// them on a target: the selected channel (it follows the selection) or one fixed channel. Several
// routes on one input make splits and layers. A device with no route of its own plays the selected
// channel. Routes are saved in the project (midiRoutes[]).
namespace bb::midi
{
struct Route
{
    juce::String id, device, deviceName; // device: JUCE's identifier; the name matches when it changes
    int channel = 0;                     // 1-16, or 0 for any
    int lo = 0, hi = 127;                // key range (a split)
    int transpose = 0;                   // -48..48 semitones
    juce::String velocity = "lin";       // lin | soft | hard | fixed
    int fixed = 100;                     // the velocity when fixed
    juce::String target = "sel";         // sel, or a channel id
    double bendRange = 2;

    juce::var toVar() const;
    static Route fromVar (const juce::var& v);
};

std::vector<Route> routesOf (const juce::var& project);
void setRoutes (juce::var& project, const std::vector<Route>& routes);

// the velocity (0..1) a route makes of a MIDI velocity (1..127)
double shapeVelocity (const Route& r, int velocity);

// What a note from a device plays: (route index or -1 for the default route, channel id, note, velocity).
struct Hit
{
    int route = -1;
    juce::String channel;
    int note = 60;
    double velocity = .8;
};
// channels: the project's playable channel ids (not vocal tracks); selected: B.S.sel
std::vector<Hit> resolve (const std::vector<Route>& routes, const juce::StringArray& channels, const juce::String& selected, const juce::String& deviceId,
                          const juce::String& deviceName, int midiChannel, int note, int velocity);
} // namespace bb::midi
