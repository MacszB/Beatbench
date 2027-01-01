#pragma once

#include <set>

#include "ui/LayerCache.h"
#include "model/ProjectState.h"
#include "ui/Guide.h"
#include "ui/SoundPicker.h"
#include "ui/Widgets.h"

#include <functional>

// The channel rack (rack.js): a bar with the pattern selector (previous, next, New) and Add
// channel, then a row per channel of the current pattern: the on/off light (right-click solos),
// pan and volume knobs, the mixer insert number, the name button (click selects and plays it) and
// the step cells (click toggles, drag paints, right-click erases, Shift-click gives a soft hit,
// scrolling over a lit step changes its velocity). Every edit is one undo step.
namespace bb::ui
{
class ChannelRack final : public juce::Component, public juce::DragAndDropTarget, public SpotSource
{
public:
    explicit ChannelRack (model::ProjectState& state);
    std::function<void (const juce::var& channel)> onAudition; // hear a channel once
    std::function<void (const juce::String& hint)> onHint;
    std::function<void (const juce::String& text)> onToast; // after a change (the toast offers Undo)
    std::function<void (const juce::String& text)> onNote;  // nothing changed: a refusal or a note (no Undo)
    std::function<void (const juce::String& channelId)> onOpenSampler, onSampleChannel; // a sampler's window; "Sample this sound"
    std::function<void (const juce::String& channelId)> onShowPlugin;   // a VST3 channel's own window
    std::function<void (const juce::String& channelId)> onOpenRoll, onOpenMixer, onOpenVocal, onEffects; // the channel in the piano roll / mixer / vocal studio, its VST3 effects
    std::function<void()> onSyncPlugins; // before a copy: what the plug-ins are set to now goes into the project
    void copyCell (const juce::String& channelId);  // its steps and notes in this pattern (Ctrl C)
    // several channels picked (Ctrl-click names, Ctrl A all, Ctrl D none): moved, muted, cloned, copied,
    // cleared or deleted together, each action one undo step
    std::set<juce::String> picked;
    void pickedMenu();
    bool batch = false; // (a group action: the single-channel actions leave the undo step to it)
    void pasteCell (const juce::String& channelId); // (Ctrl V)
    std::function<void (juce::PopupMenu&)> extendAddMenu;                // + Add channel: the plug-ins
    std::function<void()> onArmChanged;                                  // an audio track armed or not (monitoring follows)
    std::function<void (juce::PopupMenu&, const juce::String& channelId)> extendChannelMenu; // a VST3 channel's extras
    // sounds from My sounds dropped: onto a channel (its id), or on empty space ("")
    std::function<void (const juce::StringArray& libItemIds, const juce::String& channelId)> onDropLib;
    // B.setSound: the channel plays another built-in sound (keeps its steps, notes and mix)
    void setSound (const juce::String& channelId, const juce::String& soundId);
    void addChannelOf (const juce::String& soundId); // B.addChannel
    void pickSound (const juce::String& channelId);  // every sound, heard before it is chosen
    std::function<void (SoundPicker::Request)> onPickSound;

    // drops from the browser: a sound swaps a channel's sound or adds a channel; My sounds likewise
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    void paintOverChildren (juce::Graphics&) override;
    void refresh(); // after any change to the project

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    // rack.js 'step': the step playing now is outlined and a lit one flashes as it plays (song steps: the
    // current pattern's clip under the playhead; stopped or elsewhere in the song: none). Called ~30 times a second.
    void setPlayStep (bool playing, double songStep);
    int nowStep = -1;
    double hitMs = 0;
    void repaintColumn (int step);
    void paintPlayStep (juce::Graphics&);
    LayerCache* layer = nullptr;
    int hoverRow = -1, hoverStep = -1; // the step under the mouse (lit a little: you see where a click lands)
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static constexpr int rowHeight = 36, barHeight = 44;

    void deleteChannel (const juce::String& id); // rack.js delCh
    void clearAll(); // every channel out of the project, in one undo step
    void scrollRows (int px); // down by px (the wheel; the self-test)
    // rack.js keys, while the rack is in front: Ctrl C / V copy and paste the selected channel's steps,
    // Alt Up / Down move it, Delete deletes it, Up / Down pick the channel above or below
    bool handleKey (const juce::KeyPress& key);
    juce::Slider* volumeForTest (const juce::String& id) { for (auto& r : rows) if (r.id == id) return r.vol.get(); return nullptr; }
    juce::Point<int> stepCentreForTest (int row, int step) const { return stepBounds (row, step).getCentre(); }
    juce::Point<int> nameCentreForTest (int row) const { return nameBounds (row).getCentre(); }
    std::vector<juce::Rectangle<int>> spotsFor (const juce::String& id, bool reveal) override; // tours and the tutorial
    void newPatternFromOutside() { newPattern(); }  // the playlist's pattern menu
    void renamePatternFromOutside() { renamePat.triggerClick(); }
    // shell.js B.patMenu / B.deletePattern: a pattern's menu (rename, open in the rack, clone, delete), from the
    // rack's pattern button, the playlist's and the browser's patterns
    void patternMenu (const juce::String& patternId);
    void deletePattern (const juce::String& patternId);
    std::function<void()> onShowRack; // "Open in channel rack"
    struct RightClick final : juce::MouseListener
    {
        bool down = false;
        void mouseDown (const juce::MouseEvent& e) override { down = e.mods.isPopupMenu(); }
    } patNameClick;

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
    // an audio track's lane (instead of steps): its arm button and the input it records
    juce::Rectangle<int> laneBounds (int row) const;
    juce::Rectangle<int> armBounds (int row) const { return laneBounds (row).withWidth (laneBounds (row).getHeight()).reduced (5); }
    bool isAudio (int row) const;
    void inputMenu (int row);
    void setStep (int row, int step, double value, bool inStroke = false);
    // a paint or erase stroke: each step changes and is drawn at once; the project is told (the player, the
    // other views) at most 20 times a second and when the stroke ends, and the sound plays at most every 90 ms
    bool strokeDirty = false;
    double strokeToldMs = 0, strokeHeardMs = 0;
    void tellStroke (bool now);
    void addChannelMenu();
    void changePattern (int delta);
    void newPattern();
    void channelMenu (int row);
    void stepTool (const juce::String& id, const std::function<void (juce::Array<juce::var>&)>& fn);
    void cloneChannel (const juce::String& id);
    void renameChannel (const juce::String& id);
    void moveChannel (const juce::String& id, int delta);
    void changeSound (const juce::String& id, const juce::String& soundId);
    void trySound (const juce::String& id, const juce::String& soundId);
    juce::var tried; // the channel as it was, while it tries another sound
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
    // the rows' knobs live in this see-through layer over the rows' area: scrolled under the top bar or the
    // inspector they are cut off like the rest of the row (they used to vanish whole, before the row did)
    juce::Component knobLayer;
    void placeRowKnobs(); // (scrolling moves only these, not the whole layout)
    juce::TextButton prevPat { "<" }, nextPat { ">" }, patName, newPat { "New" }, addChannel { "+ Add channel" }, clearBtn { "Clear all" };
    // the inspector (rack.js insp): the selected channel's sound, flipped through its category with the arrows
    // (heard in the beat while it plays) or picked from the list; its step tools; Delete
    juce::TextButton soundPrev { "<" }, soundName, soundNext { ">" }, stepToolsBtn { "Step tools" }, deleteBtn { "Delete" };
    void stepSound (int delta); // B.stepSound
public:
    void stepSoundForTest (int delta) { stepSound (delta); }
private:
    void syncInspector();
    int scrollY = 0;
    int dropRow = -2; // a drag over the rack: the row under it, -1 for empty space, -2 for none
    // painting steps
    int paintRow = -1;
    juce::Point<int> paintLast; // the stroke's last point: the steps in between are painted too
    bool erasing = false;       // a right-button stroke: it erases across rows
    int panFromY = -1;          // middle-drag moves the rows (B.pan)
    double paintValue = 0;
    bool wheelGesture = false;
    juce::uint32 lastWheel = 0;
};
} // namespace bb::ui
