#pragma once

#include "ui/LayerCache.h"
#include "model/ProjectState.h"
#include "model/Settings.h"
#include "ui/Widgets.h"

#include <functional>

// The Sidechain window (sidechain.js): the automatic sidechain switched on or off; presets (built in
// and your own); the dip's curve (shapes, or drag its points; double-click adds one, right-click
// removes it, Shift-drag a segment bends it); depth, length, timing and velocity; what triggers it
// (the kick, chosen channels, or a rhythm grid of its own); which channels duck and how deep; and
// whether the whole sound, only its lows or only its highs dip. Every change is undoable.
namespace bb::ui
{
class SidechainView final : public juce::Component, private juce::Timer
{
public:
    SidechainView (model::ProjectState& state, model::Settings& settings);
    ~SidechainView() override;
    void refresh();
    std::function<void (bool)> onBypass; // the held Bypass button
    // Preview: a kick and a held chord through these settings, without the song
    std::function<void (bool)> onPreview;
    std::function<bool()> isPreviewing;
    // where the dip is as heard now (the preview's or the song's): the curve's playhead, the
    // gain-reduction bars and the rhythm grid's step
    struct Live
    {
        bool valid = false;
        double phase = 0, lvl = 0;
        int step = -1;
    };
    std::function<Live()> live;
    std::function<void (const juce::String&)> onToast;
    std::function<void()> onListen, onSongDepth; // autopilot: listen again; Follow the song
    juce::String autopilotText;                  // what autopilot last did

    void paint (juce::Graphics&) override;
    void resized() override;

    class Curve;

private:
    friend class Curve;
    juce::var asc() const;                                   // S.asc, filled
    void change (const std::function<void (juce::var& a)>& f, bool gesture = false, bool custom = false);
    void applyPreset (const juce::var& p);
    juce::Array<juce::var> allPresets() const;
    void rebuildSide();
    void own (juce::var& a, const juce::String& kind, const juce::String& id = {}); // B.ascOwn
    juce::String summary() const;
    void timerCallback() override;
    double reduction() const; // how far the dip has the sound down right now (0..1)

    model::ProjectState& state;
    model::Settings& settings;
    std::unique_ptr<Curve> curve;
    LayerCache* layer = nullptr;
    juce::TextButton onBtn { "On" }, offBtn { "Off" }, savePreset { "Save..." }, delPreset { "Delete" }, bypass { "Hold to bypass" }, fit { "Fit to hits" },
        velBtn { "Follow velocity" }, flip { "Reverse" }, snapBtn { "Snap" }, previewBtn { "Preview" };
    juce::TextButton moreBtn { "More settings" }; // a narrow window: the side panel instead of the curve
    bool narrow = false;
    void resizedNarrow();
    juce::OwnedArray<juce::TextButton> shapeBtns;
    juce::ComboBox preset, lenBox;
    std::unique_ptr<Knob> depth, timing;
    juce::Component side;
    juce::Viewport sideView;
    std::vector<std::unique_ptr<juce::Component>> sideItems;
    juce::String builtFor;
    bool snap = true;
    Live liveNow;
    bool wasLive = false, wasPreviewing = false, bypassDown = false;
    int lastStep = -1;
    std::vector<std::pair<juce::String, juce::Component*>> grBars; // the Ducks rows' gain-reduction bars
    std::vector<juce::TextButton*> stepBtns;                      // the rhythm grid
};
} // namespace bb::ui
