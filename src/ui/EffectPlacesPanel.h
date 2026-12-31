#pragma once

#include "ui/Widgets.h"

#include <functional>

// Where a plug-in effect plays: the channels and the whole song, with a tick for each. In a call-out.
namespace bb::ui
{
struct EffectPlacesAsk
{
    juce::String title, button; // "Where should Reverb go?", "Add"
    struct Strip { juce::String id, name; juce::Colour colour; bool on = false; };
    std::vector<Strip> strips; // the song (master) first
    bool linked = true;
    std::function<void (const juce::StringArray& strips, bool linked)> onDone;
};
std::unique_ptr<juce::Component> makeEffectPlaces (EffectPlacesAsk ask);
} // namespace bb::ui
