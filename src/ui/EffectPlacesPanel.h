#pragma once

#include "model/EffectPlaces.h"
#include "ui/Widgets.h"

#include <functional>

// "What should Reverb affect?": one sound, that sound in one pattern, several sounds, or the whole song. In a call-out.
namespace bb::ui
{
struct EffectPlacesAsk
{
    juce::String plugin, button; // its name; "Add" or "OK"
    juce::String channel, channelName, pattern; // the sound it is about (empty: none picked), and the open pattern (empty: it can't be mixed apart there)
    struct Sound { juce::String id, name; juce::Colour colour; bool on = false; };
    std::vector<Sound> sounds; // the channels (and "master" when it is on both)
    model::EffectScope scope = model::EffectScope::everyPattern;
    bool linked = true;
    std::function<void (model::EffectScope scope, const juce::StringArray& channels, bool linked)> onDone;
};
std::unique_ptr<juce::Component> makeEffectPlaces (EffectPlacesAsk ask);
} // namespace bb::ui
