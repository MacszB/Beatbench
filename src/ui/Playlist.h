#pragma once

#include "model/ProjectState.h"
#include "ui/Theme.h"

#include <functional>

// The playlist (list.js): track names, the bar ruler (click sets the start marker), the song's
// pattern clips (with their notes and steps drawn small) and the playhead. Draw tool: click empty
// space to place the current pattern, drag a clip to move it (snaps to bars; Alt moves freely by
// steps), drag its right edge to trim it or repeat the pattern, right-click to delete. Scroll moves
// up and down, Shift+scroll sideways, Ctrl+scroll zooms, Alt+scroll changes the track height.
namespace bb::ui
{
class Playlist final : public juce::Component, private juce::Timer
{
public:
    explicit Playlist (model::ProjectState& state);
    std::function<double()> playheadStep; // the song step heard now, or < 0 when stopped
    std::function<void (const juce::String& hint)> onHint;
    void refresh() { repaint(); }
    bool handleKey (const juce::KeyPress& key, juce::juce_wchar letter); // while the playlist is in front
    // a drop at a point (B.listPos): the bar's first step and the track
    std::pair<double, int> dropAt (juce::Point<int> p) const { return { std::max (0.0, std::floor (stepAt (p.x) / 16) * 16), std::max (0, trackAt (p.y)) }; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int RU = 26, TLW = 112;

private:
    void timerCallback() override;
    double barWidth() const { return 64 * zoom; }
    double stepWidth() const { return barWidth() / 16; }
    double stepAt (int x) const { return (x - TLW + scrollX) / stepWidth(); }
    int trackAt (int y) const { return static_cast<int> (std::floor ((y - RU + scrollY) / trackH)); }
    int clipAt (juce::Point<int> p, bool* onRightEdge = nullptr) const;
    juce::Rectangle<float> clipRect (const juce::var& clip) const;

    bool isSelected (const juce::var& k) const;
    void prune();
    juce::Array<juce::var> selection, clipboard;
    bool boxSelecting = false, boxAdd = false;
    juce::Point<int> boxStart, boxEnd;
    std::vector<std::tuple<juce::var, double, int>> group;
    model::ProjectState& state;
    double zoom = 1, scrollX = 0, scrollY = 0;
    int trackH = 50;
    double lastPlayhead = -1;
    struct Drag { int index = -1; bool resize = false; double s0 = 0, l0 = 0; int t0 = 0; juce::Point<int> start; } drag;
};
} // namespace bb::ui
