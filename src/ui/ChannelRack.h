#pragma once

#include "model/ProjectState.h"
#include "ui/Widgets.h"

#include <functional>

// The channel rack (rack.js): a bar with the pattern selector (previous, next, New) and Add
// channel, then a row per channel of the current pattern: the on/off light (right-click solos),
// pan and volume knobs, the mixer insert number, the name button (click selects and plays it) and
// the step cells (click toggles, drag paints, right-click erases, Shift-click gives a soft hit,
// scrolling over a lit step changes its velocity). Every edit is one undo step.
namespace bb::ui
{
class ChannelRack final : public juce::Component
{
public:
    explicit ChannelRack (model::ProjectState& state);
    std::function<void (const juce::var& channel)> onAudition; // hear a channel once
    std::function<void (const juce::String& hint)> onHint;
    std::function<void (const juce::String& text)> onToast;
    std::function<void (const juce::String& channelId)> onOpenSampler, onSampleChannel; // a sampler's window; "Sample this sound"
    void refresh(); // after any change to the project

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int rowHeight = 36, barHeight = 44;

    void deleteChannel (const juce::String& id); // rack.js delCh
    void newPatternFromOutside() { newPattern(); }  // the playlist's pattern menu
    void renamePatternFromOutside() { renamePat.triggerClick(); }

private:
    struct Row
    {
        juce::String id;
        std::unique_ptr<Knob> pan, vol;
    };
    void rebuildRows();
    juce::var pattern() const;
    juce::Rectangle<int> rowBounds (int i) const;
    juce::Rectangle<int> stepBounds (int row, int step) const;
    std::pair<int, int> hitStep (juce::Point<int>) const; // row, step (or -1)
    int hitRow (juce::Point<int>) const;
    juce::Rectangle<int> ledBounds (int row) const;
    juce::Rectangle<int> nameBounds (int row) const;
    void setStep (int row, int step, double value);
    void addChannelMenu();
    void changePattern (int delta);
    void newPattern();
    void channelMenu (int row);
    void stepTool (const juce::String& id, const std::function<void (juce::Array<juce::var>&)>& fn);
    void cloneChannel (const juce::String& id);
    void renameChannel (const juce::String& id);
    void moveChannel (const juce::String& id, int delta);
    void changeSound (const juce::String& id, const juce::String& soundId);
    void patternSettingsChanged();
    juce::ComboBox lengthBox, grooveBox;
    juce::TextButton clonePat { "Clone" }, renamePat { "Rename" };
    std::unique_ptr<Knob> swingKnob;
    // the inspector at the bottom (rack.js insp): the selected channel's tone, tune, attack and release
    struct InspKnob { const char* key; const char* label; std::unique_ptr<Knob> knob; };
    std::vector<InspKnob> insp;
    static constexpr int inspHeight = 46;

    model::ProjectState& state;
    std::vector<Row> rows;
    juce::TextButton prevPat { "<" }, nextPat { ">" }, patName, newPat { "New" }, addChannel { "+ Add channel" };
    int scrollY = 0;
    // painting steps
    int paintRow = -1;
    double paintValue = 0;
    bool wheelGesture = false;
    juce::uint32 lastWheel = 0;
};
} // namespace bb::ui
