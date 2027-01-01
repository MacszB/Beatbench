#pragma once

#include "ui/LayerCache.h"
#include "model/ProjectState.h"
#include "ui/Guide.h"
#include "ui/Widgets.h"

#include <functional>
#include <map>

// The mixer window (rack.js renderMix and fx): the master strip and one strip per channel (name,
// insert number, pan knob, volume fader, mute and solo lights), and below them the selected
// strip's effects: a channel's EQ (low, mid, high), reverb and delay sends, drive and width; the
// master's width and clipper. Every change is undoable (a drag is one step).
namespace bb::ui
{
class MixerView final : public juce::Component, public SpotSource, private juce::Timer
{
public:
    explicit MixerView (model::ProjectState& state);
    std::function<float()> masterLevel; // the master meter (when there are no strip meters)
    std::function<std::pair<float, float> (const juce::String& id)> meterOf; // peaks since the last call; "master" too
    std::function<void (const juce::String& id)> setTap;                    // the strip the spectrum follows
    std::function<int (float* dest, int n)> readTap;                        // its latest samples
    std::function<void()> onOpenSidechain;
    std::function<void (const juce::String& channelId)> onOpenVocal;
    std::function<void (const juce::String& message)> onToast;
    std::function<void (const juce::String& hint)> onHint; // what is under the mouse (rack.js data-h)
    std::function<juce::Array<juce::var>()> userAscPresets;
    std::function<void (const juce::String& midiTarget)> onLearn; // right-click on a painted light
    // the plug-in effects: strip: a channel's id, "<channel>@<pattern>" or "master"; near: where on the screen
    std::function<void (const juce::String& strip, juce::Rectangle<int> near)> onAddEffect;
    std::function<void (const juce::String& strip, const juce::String& uid, juce::Rectangle<int> near)> onEffectMenu;
    std::function<void (const juce::String& uid)> onOpenEffect;
    std::function<void (const juce::String& uid, juce::Rectangle<int> near)> onEffectScope; // what it affects
    std::function<void (const juce::String& strip, const juce::String& uid)> onRemoveEffect;
    std::function<bool (const juce::String& uid)> effectHere; // false: it isn't on this computer
    std::function<void (const juce::String& channelId, bool own)> onOwnMix; // a mix of its own in the open pattern, or the shared one again
    std::function<void()> onFinish; // the Finish the song window
    void select (const juce::String& stripId) { selected = stripId; refresh(); } // a channel's strip (or "master")
    void refresh();

    void hoverForTest (const juce::String& uid) { lightUp (uid); }
    std::vector<juce::Rectangle<int>> spotsFor (const juce::String& id, bool reveal) override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    int hoverStrip = -1; // the strip under the mouse (a lighter edge: it can be clicked)

    juce::Slider* faderForTest (const juce::String& id) { for (auto& s : strips) if (s.id == id) return s.fader.get(); return nullptr; }
    static constexpr int stripW = 84, slotH = 21, slotsH = 4 * slotH + 10, stripH = 268 + slotsH; // (the plug-ins at the foot of each strip)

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
    void timerCallback() override;
public:
    bool light = false; // Settings, Meters and spectrum: Light redraws them half as often
private:
    int lightTick = 0;
    void paintSpectrum (juce::Graphics&, juce::Rectangle<float> box);
    void paintMoving (juce::Graphics&);
    LayerCache* layer = nullptr;
    // the selected strip's plug-ins, one under the other: on or off, its name, what it affects, remove
    struct PlugList final : public juce::Component, public juce::SettableTooltipClient
    {
        static constexpr int rowH = 46;
        explicit PlugList (MixerView& m) : view (m) {}
        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        juce::Rectangle<int> row (int i) const { return { 0, i * rowH, getWidth(), rowH - 4 }; }
        juce::Rectangle<int> power (int i) const { return row (i).withWidth (34); }
        juce::Rectangle<int> remove (int i) const { return row (i).removeFromRight (26); }
        juce::Rectangle<int> scope (int i) const;
        MixerView& view;
        int over = -1, part = 0; // 1 power, 2 what it affects, 3 remove, 0 the rest: its window
    };
    PlugList plugs { *this };
    juce::Viewport plugView;
    juce::Rectangle<int> slotBounds (int stripIndex, int slot) const;
    std::pair<int, int> slotAt (juce::Point<int> p) const; // the strip and which of its plug-ins (or the one after: add); -1: none
    juce::Rectangle<int> onScreen (juce::Rectangle<int> r) const { return localAreaToGlobal (r); }
    void lightUp (const juce::String& uid); // shows on the strips what this plug-in affects (empty: nothing)
    juce::String litUid;
    juce::StringArray lit;
    std::pair<int, int> overSlot { -1, -1 };
    juce::String strip (const juce::String& id) const; // the strip shown for a channel: the open pattern's own, or the one all share
    juce::var mixHere (const juce::String& id) const;     // and what holds its settings
    juce::TextButton shareMix { "Every pattern" }, ownMix;
    void setAsc (const std::function<void (juce::var& a)>& f);
    std::map<juce::String, std::pair<float, float>> shown; // meter levels on screen (falling slowly)
    std::vector<float> sm;                                // the spectrum, smoothed
    std::vector<float> scope;
    juce::Rectangle<int> eqBox, scopeBox, curveBox, sideArea;
    juce::ComboBox duckSrc, ascPreset;
    std::unique_ptr<Knob> damt, drel, ascDepth;
    juce::TextButton ascOff { "Off" }, ascOn { "On" }, ascEdit { "Edit..." }, ascInOut, openVocal { "Open the vocal studio" };
    juce::Rectangle<int> stripBounds (int i) const { return { 8 + i * (stripW + 6), 8, stripW, stripH }; }
    juce::Rectangle<int> ledBounds (int i, bool solo) const;
    void set (const juce::String& id, const juce::String& key, double value); // a gesture step

    model::ProjectState& state;
    std::vector<Strip> strips;
    std::vector<FxKnob> fx;
    juce::String selected = "master", fxFor;
    int quietTicks = 0; // timer ticks the tap has been silent (the spectrum stops redrawing)
    juce::TextButton addBtn { "+ Add plug-in" }, finishBtn { "Finish the song..." };
    juce::ComboBox clipMode;
};
// The mixer in a scroll view (the window can be shorter than the strips and the effects below them).
class MixerScroll final : public juce::Component
{
public:
    explicit MixerScroll (MixerView& m) : mixer (m)
    {
        view.setViewedComponent (&mixer, false);
        view.setScrollBarsShown (true, true);
        addAndMakeVisible (view);
        mixer.addMouseListener (&pan, true); // middle-drag moves the view (B.pan)
    }
    ~MixerScroll() override { mixer.removeMouseListener (&pan); }
    void resized() override
    {
        view.setBounds (getLocalBounds());
        mixer.setSize (std::max (view.getMaximumVisibleWidth(), 980), std::max (view.getMaximumVisibleHeight(), MixerView::stripH + 24 + 352));
    }

private:
    MixerView& mixer;
    juce::Viewport view;
    struct Pan final : juce::MouseListener
    {
        MixerScroll& o;
        juce::Point<int> from { -1, -1 }, start;
        explicit Pan (MixerScroll& s) : o (s) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! e.mods.isMiddleButtonDown())
                return;
            from = e.getScreenPosition();
            start = o.view.getViewPosition();
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (from.x >= 0)
                o.view.setViewPosition (start - (e.getScreenPosition() - from));
        }
        void mouseUp (const juce::MouseEvent&) override { from = { -1, -1 }; }
    } pan { *this };
};
} // namespace bb::ui
