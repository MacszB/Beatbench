#pragma once

#include "ui/LayerCache.h"
#include "ui/Glide.h"

#include "model/ProjectState.h"
#include "ui/Theme.h"

#include <functional>
#include <map>

// The playlist grid (list.js): track names with their on/off lights, the bar ruler (click: the start
// marker; drag: the loop range), the song's pattern clips (their notes and steps drawn small) and
// vocal clips (their waveform), automation lanes under the tracks, and the playhead.
// Draw tool: click empty space to place the current pattern, drag a clip to move it (Shift: a copy),
// drag either edge to trim it (the right edge past the end repeats the pattern), right-click deletes.
// Slice cuts a clip where you click; Select draws a box (Ctrl-drag does with any tool). Scroll moves
// up and down, Shift+scroll sideways, Ctrl+scroll zooms, Alt+scroll changes the track height.
namespace bb::ui
{
class Playlist final : public juce::Component, public juce::DragAndDropTarget, private juce::Timer
{
public:
    explicit Playlist (model::ProjectState& state);
    // the playhead dragged: playback waits, silent, while it moves, and plays on from where it is let go
    std::function<void()> onHold;
    std::function<void (double songStep)> onSeek;
    std::function<bool()> isRecording; // (it can't be moved then)
    std::function<double()> playheadStep; // the song step heard now, or < 0 when stopped
    std::function<void (const juce::String& hint)> onHint;
    std::function<void (const juce::String& message)> onToast;
    std::function<void (const juce::String& takeId)> onPickTake; // a vocal clip clicked: its take in the vocal studio
    std::function<void (const juce::var& clip)> onOpenClip;       // a clip double-clicked: its pattern in the rack, its take in the vocal studio
    std::function<void()> onViewChange;                           // zoom, scroll or tool changed (the toolbar and overview)
    void refresh() { repaint(); if (onViewChange) onViewChange(); }
    bool handleKey (const juce::KeyPress& key, juce::juce_wchar letter); // while the playlist is in front
    // a drop at a point (B.listPos): the bar's first step and the track
    std::pair<double, int> dropAt (juce::Point<int> p) const { return { std::max (0.0, std::floor (stepAt (p.x) / 16) * 16), std::max (0, trackAt (p.y)) }; }

    // the view (B.L lsnap, lsnapOn, ltool, follow)
    int snap = 16;          // 16 bar, 4 beat, 1 step
    bool snapOn = true, follow = true;
    juce::String tool = "draw"; // draw, slice, select
    void setTool (const juce::String& t);
    void fit();                  // the whole song across, the used tracks down
    void zoomBy (double factor); // around the middle of the view
    // for the overview strip: what is shown, in steps
    double viewStart() const { return scrollX / stepWidth(); }
    double viewSteps() const { return (getWidth() - TLW) / stepWidth(); }
    void showFrom (double step) { scrollX = std::max (0.0, step * stepWidth()); repaint(); if (onViewChange) onViewChange(); }
    void showRange (double a, double b); // zoom so steps a..b fill the view

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    // middle-drag moves the view (B.pan)
    juce::Point<double> panFrom { -1, -1 }, panScroll; Glide glide;
    // a pattern dragged from the browser (list.js drop): placed on the track and step under it
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("pat:"); }
    void itemDropped (const SourceDetails&) override;
    void placePattern (const juce::String& patternId, juce::Point<int> at); // (the self-test drops one too)

    static constexpr int RU = 26, TLW = 112, AH = 46; // ruler height, track name column, automation lane height

    bool sliceForTest (const juce::var& clip, double step) { return sliceAt (clip, step); }

private:
    void timerCallback() override { if (line.kind != 0 || ! playheadStep || playheadStep() < 0) movePlayhead(); }
    double barWidth() const { return 64 * zoom; }
    double stepWidth() const { return barWidth() / 16; }
    double stepAt (int x) const { return (x - TLW + scrollX) / stepWidth(); }
    int trackAt (int y) const { return static_cast<int> (std::floor ((y - RU + scrollY) / trackH)); }
    int tracks() const;
    double lanesTop() const { return RU + tracks() * trackH; } // in content coordinates (add -scrollY for the screen)
    int clipAt (juce::Point<int> p, char* edge = nullptr) const; // edge: 'L', 'R' or 0
    juce::Rectangle<float> clipRect (const juce::var& clip) const;
    double snapOf (const juce::MouseEvent& e) const { return e.mods.isAltDown() || ! snapOn ? 1.0 : static_cast<double> (snap); }
    double fineOf (const juce::MouseEvent& e, const juce::var& clip) const;
    void grow (const juce::var& clip);
    void tidy (juce::var& clip);
    bool sliceAt (const juce::var& clip, double step);
    void drawAudioClip (juce::Graphics&, const juce::var& clip, bool muted);
    const std::vector<float>* peaksOf (const juce::String& takeId);
    void headerDown (const juce::MouseEvent&);
    void laneDown (const juce::MouseEvent&);
    void laneMove (const juce::MouseEvent&);
    int pointAt (int lane, juce::Point<int> p) const;
    float laneY (int lane, double v) const { return static_cast<float> (lanesTop() + lane * AH + 6 + (1 - v) * (AH - 12) - scrollY); }

    bool isSelected (const juce::var& k) const;
    void prune();
    void boxSelect();
    juce::Array<juce::var> selection, clipboard, boxPrev;
    juce::var hoverClip; // the clip under the mouse (a light lift: what a click grabs)
    double cbS0 = 0, cbSpan = 16, cbLast = -1; // B.CB.clips: where the copies started, their span, the last paste (pasting again tiles on)
    bool boxSelecting = false, boxAdd = false, boxMoved = false, boxMod = false;
    juce::var boxHit;
    juce::Point<int> boxStart, boxEnd;
    model::ProjectState& state;
    double zoom = 1, scrollX = 0, scrollY = 0;
    int trackH = 50;
    double lastPlayhead = -1, cutAt = -1;
public:
    void movePlayhead();
    void paintPlayhead (juce::Graphics&);
    std::function<void (juce::Rectangle<int>)> onPlayheadMoved; // only the playhead moved there (its window keeps the picture under it)
private:
    // the playhead (while the song plays) or the start marker (its triangle in the ruler), being dragged
    struct LineDrag
    {
        char kind = 0; // 'p' playhead, 's' start marker
        int x0 = 0, x = 0;
        bool moved = false, alt = false;
        double s = 0;
    } line;
    double settleStep = -1; // just let go: shown until the sound gets there
    juce::uint32 settleUntil = 0;
    char lineAt (const juce::MouseEvent& e) const;
    void lineMove();
    struct Item
    {
        juce::var k;
        double s = 0, len0 = 0, off0 = 0, sec0 = 0;
        int t = 0;
    };
    struct Drag
    {
        juce::var prime;
        char edge = 0;
        bool erase = false, active = false;
        double off = 0, ds = 0;
        int t0 = 0, dt = 0;
        juce::Array<juce::var> orig; // a Shift-drag: the clips copied (they stay put)
        std::vector<Item> group;
    } drag;
    struct Ruler
    {
        bool on = false, moved = false, committed = false;
        int x0 = 0;
    } ruler;
    struct LaneDrag
    {
        int lane = -1;
        juce::var point;
    } laneDrag;
    std::map<juce::String, std::vector<float>> peaks; // vocal takes' waveforms, 200 a second
};
} // namespace bb::ui
