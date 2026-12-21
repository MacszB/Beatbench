#pragma once

#include "midi/MidiFile.h"
#include "ui/Theme.h"

#include <functional>

// The MIDI import window (midi.js render, optsHTML, what): the file's parts, each with a tick to
// import it, a small picture of its notes and what it becomes; the options; a line saying what Import
// will do. A full-window overlay; Escape or a click outside closes it.
namespace bb::ui
{
class MidiImportDialog final : public juce::Component
{
public:
    MidiImportDialog();
    ~MidiImportDialog() override;
    // project: the open project (for the channels a part can go onto); channel mode imports into `ch`
    void open (const midi::File& file, const juce::String& fileName, const juce::var& project, bool channelMode, const juce::String& ch,
               std::optional<std::pair<double, int>> at);
    std::function<void (const midi::File&, const std::vector<midi::Part>&, const midi::Options&)> onImport;
    std::function<void()> onClose;
    void importNow() { if (onImport) onImport (m, parts, options()); } // the self-test's Import
    juce::String whatItWillDo() const { return whatText; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    class Row;
    void what();
    juce::Rectangle<int> box() const;
    midi::Options options() const;

    midi::File m;
    std::vector<midi::Part> parts;
    juce::var S;
    juce::String file, ch;
    bool channelMode = false;
    std::optional<std::pair<double, int>> at;
    juce::String title, facts, whatText;

    juce::Viewport partsView;
    juce::Component partsList;
    std::vector<std::unique_ptr<Row>> rows;
    juce::ToggleButton useTempo, useKey, place, trim { "Skip empty bars at the start" }, replace;
    juce::ComboBox quant, group, len;
    juce::TextButton go { "Import" }, cancel { "Cancel" };
};
} // namespace bb::ui
