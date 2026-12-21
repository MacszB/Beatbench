#pragma once

#include "model/ProjectState.h"
#include "model/SoundLibrary.h"
#include "sampler/SamplerVoice.h"
#include "ui/Theme.h"

#include <functional>
#include <map>

// The sampler window (sampler.js): a sampler channel's sample, trimmed, faded, tuned, fitted to the
// tempo, looped, chopped and shaped. The waveform shows the sample as it plays (reversed when Reverse
// is on); every marker is a position in it. Below it: the whole sample small (drag to scroll), a
// little keyboard (the root note and the slices), and the settings in cards.
namespace bb::ui
{
class SamplerView final : public juce::Component, public juce::DragAndDropTarget, private juce::Timer
{
public:
    SamplerView (model::ProjectState& state, model::SoundLibrary& library);
    ~SamplerView() override;

    // The app plays a note of a channel now (a rendered clip) and says where it is in the sample.
    std::function<std::optional<sampler::NoteInfo> (const juce::var& channel, std::optional<double> pitch, double duration, const sampler::NoteOptions&)> onPlay;
    std::function<void()> onStop;            // let the note go (it fades out)
    std::function<double()> playedSeconds;   // since the last note's clip started
    std::function<bool()> isNotePlaying;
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

    // for the self-test: what the window would do with a click at a position (0..1) of the sample
    void listenAt (double frac);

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
    void act (const juce::String& what);
    void play();
    void playNote (std::optional<double> pitch, double dur, const sampler::NoteOptions& o);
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
    double lastNoteAt = 0;

    juce::ComboBox channelBox;
    juce::TextButton newButton { "+ Sampler" }, prevButton { "<" }, nameButton, nextButton { ">" }, loadButton { "Load file..." }, saveButton { "Save to My sounds" },
        playButton { "Play" };
    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, zoomPart { "Part" }, zoomAll { "All" };
    juce::TextButton emptyA, emptyB, emptyC;
    juce::String emptyTitle, emptyText;
    std::unique_ptr<Wave> wave;
    std::unique_ptr<Overview> overview;
    std::unique_ptr<Keys> keys;
    juce::Viewport cardsView;
    juce::Component cards;
    std::vector<std::unique_ptr<Card>> cardList;
    juce::String builtFor;
};
} // namespace bb::ui
