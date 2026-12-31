#pragma once

#include "model/ProjectState.h"
#include "ui/PitchGraph.h"
#include "ui/Theme.h"

#include <functional>

// The vocal studio (vocals.js window): a vocal track and its takes (record, import, play, delete), and
// its settings in tabs: Auto-tune, Voice, Harmony, Noise cancel (vocals.js TUNE, FXS, HARM, CLEAN).
// Live effects (compressor, de-esser, radio, growl, crush, alien, doubler, tone, air) are heard at
// once; the rest is worked out on each take in the background.
namespace bb::ui
{
class VocalView final : public juce::Component, private juce::Timer
{
public:
    explicit VocalView (model::ProjectState& state);
    ~VocalView() override;
    void refresh();
    void setStatus (const juce::String& s) { status = graph.status = s; repaint(); }
    void detectKey(); // the Detect button
    void showTabFor (const juce::String& guideId); // a tour's target: the tab it is on
    void showTake (const juce::String& channelId, const juce::String& takeId); // a vocal clip picked in the playlist

    std::function<void (const juce::String& channelId)> onRecord;  // start or stop (the app owns the recorder)
    std::function<bool()> isRecording;
    std::function<float()> inputLevel;
    std::function<void (const juce::String& channelId)> onImport;
    std::function<void (const juce::String& channelId)> onDemo; // B.demoVocal
    std::function<void()> onAiVocal; // typed words, said or sung (ui/AiVocalWindow)
    std::function<void (const juce::String& takeId)> onPlayTake; // pressed while it plays: it stops
    std::function<bool (const juce::String& takeId)> isTakePlaying;
    void updateTakeButtons(); // play or stop on each take's button
    std::function<void (const juce::String& message, std::function<void()> undo)> onToast;
    std::function<juce::String (const juce::String& takeId)> cleanInfo; // what noise cancel found
    std::function<void (bool)> onHoldOriginal;
    std::function<juce::var (const juce::String&)> getSetting;
    std::function<void (const juce::String&, const juce::var&)> setSetting;
    std::function<std::pair<juce::String, juce::StringArray>()> micChoices; // the audio device's name, the Windows inputs
    std::function<juce::String()> micProblem;                               // why the chosen mic isn't open

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::var track() const;
    void rebuild();
    void set (const juce::String& key, const juce::var& v, bool gesture);
    juce::String selTake;
    int micTick = 0;
    float meter = 0; // the input level, falling slowly
    juce::String shown, tab = "tune", builtFor, status;

    model::ProjectState& state;
    PitchGraph graph { state }; // after state: it keeps a reference to it
    juce::ComboBox trackBox, micBox;
    juce::StringArray micList;
    void fillMics();
    juce::TextButton newTrack { "+ Vocal track" }, rec { "Record" }, countIn { "Count-in" }, monitorBtn { "Monitor" }, import { "Import audio..." }, demo { "Demo vocal" }, aiVocal { "AI vocal..." }, hold { "Hold for original" };
    juce::OwnedArray<juce::TextButton> tabs;
    juce::ComboBox presetBox;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" }, savePreset { "Save" }, delPreset { "Delete" };
    juce::Array<juce::var> presets() const; // built in, then yours
    void applyPreset (int index);
    void later (std::function<void()> f); // after the click that asked for it
    void deleteTake (const juce::String& id);

    juce::Viewport takesView, panelView;
    juce::Component takesList, panel;
    std::vector<std::unique_ptr<juce::Component>> items, takeItems;
};
} // namespace bb::ui
