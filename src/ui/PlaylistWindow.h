#pragma once

#include "model/ProjectState.h"
#include "model/Settings.h"
#include "ui/Playlist.h"

// The playlist window (index.html #w-list): its toolbar (the pattern to paint with, Snap and the grid
// size, the Draw / Slice / Select tools, the loop chip, zoom and Fit, Follow, + Automation, + 8 bars),
// the overview strip of the whole song, and the grid itself.
namespace bb::ui
{
class PlaylistWindow final : public juce::Component
{
public:
    PlaylistWindow (model::ProjectState& state, Playlist& grid, model::Settings& settings);
    void refresh(); // after the project or the view changed
    std::function<void (const juce::String& message)> onToast;
    std::function<void()> onNewPattern, onEditPattern; // B.newPattern, B.editPattern (F2)
    std::function<void()> onPatternMenu;              // B.patMenu for the current pattern
    std::function<void (juce::PopupMenu&, const juce::String& channelId)> extendAutoMenu; // the plug-ins' parameters

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void addAutomation();
    void addLane (const juce::String& ch, const juce::String& key);
    // the overview strip (list.js nav): every clip small, the part shown as a box
    struct Overview final : juce::Component, juce::SettableTooltipClient
    {
        explicit Overview (PlaylistWindow& w) : owner (w) {}
        PlaylistWindow& owner;
        double grab = -1; // where in the box the drag started (steps), or -1 for a jump
        double total() const;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    } overview { *this };

    model::ProjectState& state;
    Playlist& grid;
    model::Settings& settings;
    juce::TextButton pattern, snapButton { "Snap" }, draw { "Draw" }, slice { "Slice" }, select { "Select" }, loopChip, zoomOut { juce::CharPointer_UTF8 ("\xe2\x88\x92") },
        zoomIn { "+" }, fitButton { "Fit" }, followButton { "Follow" }, automation { "+ Automation" }, moreBars { "+ 8 bars" };
    juce::ComboBox snapSize;
};
} // namespace bb::ui
