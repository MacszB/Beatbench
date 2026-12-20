#pragma once

#include "model/ProjectState.h"
#include "ui/Widgets.h"

#include <functional>

// The mixer window (rack.js renderMix and fx): the master strip and one strip per channel (name,
// insert number, pan knob, volume fader, mute and solo lights), and below them the selected
// strip's effects: a channel's EQ (low, mid, high), reverb and delay sends, drive and width; the
// master's width and clipper. Every change is undoable (a drag is one step).
namespace bb::ui
{
class MixerView final : public juce::Component
{
public:
    explicit MixerView (model::ProjectState& state);
    std::function<float()> masterLevel; // the master meter
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int stripW = 78, stripH = 300;

private:
    struct Strip
    {
        juce::String id; // "master" or a channel id
        std::unique_ptr<Knob> pan;
        std::unique_ptr<juce::Slider> fader;
    };
    struct FxKnob
    {
        juce::String key, label;
        std::unique_ptr<Knob> knob;
    };
    void rebuild();
    void rebuildFx();
    juce::Rectangle<int> stripBounds (int i) const { return { 8 + i * (stripW + 6), 8, stripW, stripH }; }
    juce::Rectangle<int> ledBounds (int i, bool solo) const;
    void set (const juce::String& id, const juce::String& key, double value); // a gesture step

    model::ProjectState& state;
    std::vector<Strip> strips;
    std::vector<FxKnob> fx;
    juce::String selected = "master", fxFor;
    juce::ComboBox clipMode;
};
} // namespace bb::ui
