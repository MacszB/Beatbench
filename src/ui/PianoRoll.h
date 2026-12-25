#pragma once

#include "ui/LayerCache.h"
#include "ui/Glide.h"

#include "model/ProjectState.h"
#include "ui/Guide.h"
#include "ui/Theme.h"

#include <functional>

// The piano roll (roll.js) for the selected channel in the current pattern: piano keys on the
// left (click to hear a note), the note grid (other channels' notes as ghosts), and the velocity
// lane below. Draw tool: click empty space to add a note (the last length used), drag a note to
// move it, drag either end to change its length (all selected notes follow), right-click to erase; Alt places off the
// grid (1/8 step). Scroll moves up and down, Shift+scroll sideways, Ctrl+scroll zooms, Alt+scroll
// changes the row height. Drag in the velocity lane to set velocities. Every edit is undoable.
namespace bb::ui
{
class PianoRoll final : public juce::Component, public SpotSource
{
public:
    explicit PianoRoll (model::ProjectState& state);
    std::function<void (const juce::var& channel, int pitch)> onAudition;
    std::function<void (const juce::String& hint)> onHint;
    std::function<void (const juce::String& text)> onToast;
    std::function<void()> onImportMidi; // roll.js: Import MIDI notes into this channel...
    // roll.js ph: the playhead where this pattern is playing (-1: hidden); follow keeps it in view
    void setPlayPos (bool playing, double songPos, bool follow);
    double playPos = -1;
    void paintPlayhead (juce::Graphics&);
    LayerCache* layer = nullptr;
    // roll.js rph: the playhead can be dragged while this pattern plays; playback carries on from where it is
    // let go (in Song mode within the clip that is playing)
    std::function<void (double songStep)> onSeek;
    double songAtPlay = 0;  // the song step setPlayPos last saw (with playPos: where the pattern started)
    double phHeld = -1;     // the dragged playhead's local step (-1: not dragging)
    int hoverNote = -1;     // the note under the mouse (lit a little: what a click grabs)
    int hoverEdge = 0;      // and which of its ends (-1 the start, 1 the end, 0 neither): its handle is lit
    juce::Rectangle<int> noteRect (int index) const;
    void mouseExit (const juce::MouseEvent&) override;
    double stepWidthForTest() const { return stepWidth(); }
    double scrollXForTest() const { return scrollX; }
    void refresh();
    // Keys while the roll is the front window; `letter` is the key's letter (Ctrl+letter normalised).
    bool handleKey (const juce::KeyPress& key, juce::juce_wchar letter);

    void paint (juce::Graphics&) override;
    void resized() override
    {
        toolsButton.setBounds (2, 2, KW - 4, 22);
        keyButton.setBounds (2, 26, KW - 4, 22);
        glideButton.setBounds (2, 50, KW - 4, 22);
        if (shownKey.isEmpty())
            refresh(); // first shown: scroll to the notes
    }
    // "roll-key", "roll-tools", "roll-glide", "roll-notes:<pitch,start,length;...>" (outlines of an example)
    std::vector<juce::Rectangle<int>> spotsFor (const juce::String& id, bool reveal) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int HI = 96, LO = 24, KW = 64, VH = 84;
    static constexpr double FREE = .125;

private:
    juce::var channel() const;
    juce::var notes() const; // the selected channel's notes in the current pattern (created if needed)
    double stepWidth() const;
    juce::Rectangle<int> gridArea() const { return getLocalBounds().withTrimmedLeft (KW).withTrimmedBottom (VH); }
    juce::Rectangle<int> velArea() const { return getLocalBounds().withTrimmedLeft (KW).removeFromBottom (VH); }
    double stepAt (int x) const { return (x - KW + scrollX) / stepWidth(); }
    int pitchAt (int y) const { return HI - static_cast<int> (std::floor ((y + scrollY) / static_cast<double> (rowH))); }
    int noteAt (juce::Point<int> p) const; // index in notes(), or -1
    struct Hit { int index = -1, edge = 0; };
    Hit hitAt (juce::Point<int> p) const;  // a note or one of its ends, which reach a little outside it
    bool onPlayhead (juce::Point<int> p) const;
    void hover (juce::Point<int> p);       // the lit note and the cursor
    void scrollTowards (juce::Point<int> p); // a drag past the edge moves the view

    void showTools();
    void applyTool (const std::function<void (juce::Array<juce::var>&, double len)>& fn, const juce::String& done = {});
    void showGlide(); // how this channel's notes slide into each other (model/Portamento.h)
    void setGlide (const juce::String& key, const juce::var& value);
    juce::TextButton toolsButton { "Tools" }, glideButton { "Glide" }, keyButton { "Key" };
    void showKey(); // the song's key and scale: its rows are lit
    bool isSelected (const juce::var& n) const;
    void pruneSelection();
    model::ProjectState& state;
    juce::Array<juce::var> selection; // note objects (shared with the project)
    // B.CB.notes: copies, where they came from, the span a repeated paste moves on by, and how many times
    struct NoteClip { juce::Array<juce::var> notes; juce::String ch, pat; double span = 0; int n = 0; } clipboard;
    bool boxSelecting = false, boxAdd = false;
    juce::Point<int> boxStart, boxEnd;
    struct Grabbed { juce::var note; double s, l; int p; };
    std::vector<Grabbed> group; // the selected notes as they were when a drag began
    int rowH = 16;
    juce::String shownKey; // channel + pattern last shown: a new one scrolls to its notes
    double zoom = 1, scrollX = 0, scrollY = (HI - 72) * 16.0, lastLen = 2;
    juce::Point<double> panFrom { -1, -1 }, panScroll; Glide glide; // middle-drag moves the view (B.pan)
    struct Drag { int index = -1; int edge = 0; bool erase = false, velocity = false, moved = false; double s0 = 0, l0 = 0, step = 0, row = 0; int p0 = 0; juce::Point<int> from; } drag;
};
} // namespace bb::ui
