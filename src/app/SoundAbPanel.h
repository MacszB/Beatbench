#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "engine/AudioEngine.h"

#include <map>

namespace bb
{
// The A/B debug panel (plan, Phase 2): every library sound, played as the browser rendered it
// (reference/renders/all-44100, from tools/render-reference.html) and as Beatbench renders it,
// one after the other, for the listening check. Sounds marked "≠" are deliberate differences
// (tests/fixtures/sounds/deliberate-differences.json); selecting one shows why.
class SoundAbPanel final : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit SoundAbPanel (AudioEngine& engine);

    void paint (juce::Graphics&) override;
    void resized() override;

    // Self-test (Beatbench.exe --ab-selftest <sound id>): select the sound and play A/B; returns
    // a description of what happened once it has had time to play.
    juce::String selfTest (const juce::String& id);

private:
    struct Row
    {
        juce::String id, name, cat;
        bool deliberate = false;
    };

    int getNumRows() override { return static_cast<int> (shown.size()); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void applyFilter();
    const Row* selectedRow() const;
    std::vector<float> browserRender (const juce::String& id, double rate) const; // resampled to rate
    std::vector<float> nativeRender (const juce::String& id, double rate) const;
    void play (bool browser, bool native);
    void timerCallback() override;
    void returnKeyPressed (int) override { play (true, true); }

    AudioEngine& engine;
    juce::File repo, renders;
    std::map<juce::String, juce::String> deliberate;
    std::vector<Row> all;
    std::vector<int> shown;

    juce::Label title, info, status;
    juce::TextEditor filter;
    juce::ToggleButton onlyDeliberate { "Only the deliberate differences" };
    juce::ListBox list;
    juce::TextButton abButton { "Play A/B" }, browserButton { "Browser" }, nativeButton { "Native" }, stopButton { "Stop" };
    juce::String playingWhat;
};
} // namespace bb
