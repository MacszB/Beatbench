#pragma once

#include "model/ProjectState.h"
#include "model/SoundLibrary.h"
#include "sampler/SamplerVoice.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <functional>
#include <map>

// The sampler window (sampler.js): a sampler channel's sample, trimmed, faded, tuned, fitted to the
// tempo, looped, chopped and shaped. The waveform shows the sample as it plays (reversed when Reverse
// is on); every marker is a position in it. Below it: the whole sample small (drag to scroll), a
// little keyboard (the root note and the slices), and the settings on six tabs, one job each (a dot: that
// tab changes something). The sound's file is never changed: "Save to new channel" at the bottom keeps the
// edit as a sound of its own on a new channel, and this channel goes back to how it was when it was opened.
namespace bb::ui
{
class SamplerView final : public juce::Component, public juce::DragAndDropTarget, private juce::Timer
{
public:
    SamplerView (model::ProjectState& state, model::SoundLibrary& library);
    ~SamplerView() override;

    // The app plays a note of a channel now (a rendered clip) and says where it is in the sample.
    std::function<std::optional<sampler::NoteInfo> (const juce::var& channel, std::optional<double> pitch, double duration, const sampler::NoteOptions&, double skip)> onPlay; // skip > 0: carry on from there
    std::function<void()> onStop;            // let the note go (it fades out)
    std::function<double()> playedSeconds;   // since the last note's clip started
    std::function<bool()> isNotePlaying;
    // a key of the little keyboard, held or let go, through the channel's own effects as a MIDI keyboard plays
    // it; false: it can't be heard that way (the channel is muted), so it is played as a clip
    std::function<bool (const juce::String& channelId, int pitch, bool down)> onKey;
    std::function<bool()> isSongPlaying;
    std::function<void (const juce::String& channelId)> onSaved; // an edit was saved to this new channel
    std::function<void (const juce::String& setting, bool on)> onSetting; // smpSnap, smpHear
    void setOptions (bool snapMarkers, bool hearChanges);
    std::function<void()> onNewSampler;      // + Sampler
    // sampler.js drop: a sound from My sounds onto this sampler, or one of Beatbench's sounds sampled into it
    std::function<void (const juce::StringArray& libItemIds, const juce::String& channelId)> onDropLib;
    std::function<void (const juce::String& soundId, const juce::String& channelId)> onDropSound;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropping = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropping = false; repaint(); }
    void itemDropped (const SourceDetails&) override;
    void paintOverChildren (juce::Graphics&) override;
    std::function<void (const juce::String& channelId)> onLoadFile, onBounce;
    std::function<void (const juce::String& message, std::function<void()> undo)> onToast;
    std::function<void (const juce::String& hint)> onHint;
    std::function<void()> onOpenRoll;

    void refresh();                              // the project changed
    void showChannel (const juce::String& id);   // B.openSampler
    juce::String channelId() const;              // the channel shown (curCh)
    bool handleKey (const juce::KeyPress& key, juce::juce_wchar letter);

    void paint (juce::Graphics&) override;
    void resized() override;

    // the edit on this channel as a new sound on a new channel (its id; empty: it couldn't)
    juce::String saveToNewChannel();
    void resetChanges();            // back to how the channel was when it was opened here
    bool isEdited() const;          // something was changed since
    void forgetOpened() { opened.clear(); } // another project
    void showTab (int i);           // 0 Trim, 1 Pitch & tempo, 2 Volume, 3 Filter, 4 Loop, 5 Chop
    void act (const juce::String& what);
    void play();

    // for the self-test: what the window would do with a click at a position (0..1) of the sample
    void listenAt (double frac);
    double dragSlicePitchForTest (int slice, int up);
    bool slideForTest (const juce::String& setting, double value);  // its slider moved there
    juce::String pressKeyForTest (int key, bool keep);              // a key clicked; the Keep button's text (then pressed)
    void setRoot (int key);
    void keepKey (int key);
    juce::Point<int> cardsForTest() const { return { cards.getHeight(), cardsView.getHeight() }; } // how high the tab is, and the room for it

    class Wave;
    class Overview;
    class Keys;
    class Card;
    class Row;

private:
    friend class Wave;
    friend class Overview;
    friend class Keys;
    friend class Card;
    friend class Row;
    void timerCallback() override;
    juce::var channel() const;
    bool dropping = false;
    std::shared_ptr<const sampler::Sample> sample() const; // the view it plays
    double dur0() const;
    double regSec() const;
    void after (bool slices = false);    // smpFill, re-chop when needed, then everything follows
    void commitThen (const std::function<void (juce::var& smp, juce::var& ch)>& change, bool slices = false);
    void gestureThen (const std::function<void (juce::var& smp, juce::var& ch)>& change, bool slices = false);
    double zero (double f) const;        // snapped to a zero crossing when Snap is on
    void setFrom (const juce::String& k, double f);
    void playNote (std::optional<double> pitch, double dur, const sampler::NoteOptions& o, double skip = 0);
    std::optional<sampler::NoteInfo> infoOf (std::optional<double> pitch, double dur, const sampler::NoteOptions& o) const;
    double playSeconds() const;         // how long Play lasts
    void hearChange();                  // after a change: carry on with it, or play it
    double elapsed() const;             // of the note playing
    std::vector<bool> tabsInUse() const;
    void stepSample (int d);
    void chooseFromLibrary();
    void rebuildCards();
    void updateValues();
    juce::String structureKey() const;
    struct View { double v0 = 0, v1 = 1; };
    View& view();
    void zoomAt (double f, double factor);
    void fitView();
    void showPart();

    model::ProjectState& state;
    model::SoundLibrary& library;
    juce::String shown;     // B.L.smpCh
    bool snap = true;       // B.L.smpSnap
    std::map<juce::String, View> views;
    std::optional<sampler::NoteInfo> lastNote;
    struct Played { std::optional<double> pitch; double dur = 0; sampler::NoteOptions o; double skip = 0; } last;
    double keyAt = -1, keyEnd = -1;     // a key played live: when it began, and stops (ms)
    bool dirty = false, hear = true, wasShowing = false;
    double renderMs = 0, renderedAt = 0;
    struct Opened { juce::var smp, tune; };
    std::map<juce::String, Opened> opened; // each channel as it was when it was opened here
    int tab = 0;
    int slice = 0;          // the slice picked in the Chop tab (from 0)
    bool playSlice = false; // a change to a slice's pitch is heard on that slice
    std::pair<juce::String, int> played { {}, -1 }; // the last key clicked, and its channel
    bool standIn = false;   // the note playing began before its fit to the tempo was ready
    bool canKeep (int key) const;
    void showKeep();
    void pickSlice (int i);
    void pitchSlice (int i, double semitones);

    juce::ComboBox channelBox;
    juce::TextButton newButton { "+ Sampler" }, prevButton { "<" }, nameButton, nextButton { ">" }, loadButton { "Load file..." }, saveButton { "Keep in My sounds" },
        playButton { "Play" };
    juce::TextButton hearButton { "Hear changes" }, resetButton { "Reset changes" }, saveNewButton { "Save to new channel" }, keepButton { "Keep" };
    ChoiceSwitch tabs { { "Trim", "Pitch & tempo", "Volume", "Filter", "Loop", "Chop" } };
    juce::Rectangle<int> aboutArea, footArea;
    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, zoomPart { "Part" }, zoomAll { "All" };
    juce::TextButton emptyA, emptyB, emptyC;
    juce::String emptyTitle, emptyText;
    std::unique_ptr<Wave> wave;
    std::unique_ptr<Overview> overview;
    std::unique_ptr<Keys> keys;
    juce::Viewport cardsView;
    juce::Component cards;
    std::vector<std::unique_ptr<Card>> cardList;
    std::vector<std::unique_ptr<Card>> retired; // rows just replaced: a slider or button in them may still be in the middle of telling so
    juce::String builtFor;
};
} // namespace bb::ui
