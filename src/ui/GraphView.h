#pragma once

#include "graph/Voices.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <optional>

// The Graph window: music from equations. On the left the lines, each an equation with its own sound; on the right their
// curves, with a dot running along each one while they play. What it plays goes into the beat as sounds or as notes.
namespace bb::ui
{
struct GraphHost
{
    std::function<juce::var()> load;                               // the project's graph; none: it is empty
    std::function<void (const juce::var&, bool gesture)> save;     // into the project, as one undo step
    std::function<graph::Tune()> tune;                             // the song's tempo and key
    std::function<double()> sampleRate;
    struct Loop
    {
        std::vector<float> sound;
        size_t loopFrom = 0, startAt = 0;
        bool keepsPlace = false; // carries on where the one playing is
    };
    std::function<void (Loop)> play;
    std::function<void()> stop;
    std::function<bool()> isPlaying;
    std::function<size_t()> played;                                // where it is, in samples
    std::function<std::optional<double>()> songBeat;               // while the song plays: its beat
    struct Part { juce::String name; juce::Colour colour; std::vector<float> sound; double volume = 1; };
    std::function<void (const juce::String& title, int bars, std::vector<Part>)> useSounds; // a new pattern with these
    struct Tune { juce::String name; juce::Colour colour; double volume = 1; std::vector<graph::Voice> voices; };
    std::function<void (const juce::String& title, int bars, std::vector<Tune>)> useNotes;  // a new pattern with their notes, in the piano roll
    std::function<void (double bpm)> setTempo;
    std::function<void (const juce::String&)> tell;                // something happened that Undo takes back
};

class GraphView final : public juce::Component, private juce::Timer
{
public:
    explicit GraphView (GraphHost h);
    ~GraphView() override;
    void refresh(); // the project changed
    bool handleKey (const juce::KeyPress&);
    void open (const juce::String& example);  // one of the examples, by name ("" as it is)
    void put (const graph::Sheet& s);         // this instead of what is there (undoable)
    void clear();                             // no lines, no name (undoable)
    const graph::Sheet& sheet() const noexcept { return mine; }
    void play (int onlyLine = -1, bool buildUp = false);
    void stop();
    void paint (juce::Graphics&) override;
    void resized() override;

    // for the self-test
    void typeForTest (int line, const juce::String& y);
    void soundForTest (int line) { useLines ({ line }); }
    void fixForTest (int line);
    void select (int line);
    bool busy() const;
    double drawMs() const; // the last time all curves were drawn
    static juce::Colour colourOf (int line);

private:
    class Curves;
    class Row;
    class Details;
    struct Maker;
    friend class Curves;
    friend class Row;
    friend class Details;

    void timerCallback() override;
    void rebuild();                              // the lines changed: the rows, what is drawn and what plays
    void changed (bool gesture = false);         // something in `mine` did: saved, drawn and heard
    void typed (int line, bool loudness, const juce::String& text);
    void saveNow();
    void reread();                               // mine -> score (a line being typed keeps its last good equation)
    void make (std::optional<double> atBeat = {}); // what plays now, made again
    void lineMenu (int line, juce::Component& at);
    void examplesMenu();
    void askName();
    void nameTempo();
    void helpMenu();
    void addMenu();
    void useLines (std::vector<int> lines);
    void notesOf (const std::vector<int>& lines); // into the piano roll, in one new pattern
    std::vector<int> heardLines() const;         // the ones that play now, in order
    double beatNow() const;                      // where it is, in beats from the start of the loop
    int shownLines() const;                      // building up: how many are heard so far
    juce::String about() const;

    GraphHost host;
    graph::Sheet mine;
    std::vector<std::pair<juce::String, juce::String>> good; // each line's equations as last read without trouble
    graph::Tune tune;
    std::shared_ptr<const graph::Score> score, typedScore; // what is drawn and heard; what is written (for its problems)
    std::shared_ptr<Maker> maker;
    juce::String saved;                          // the project's graph as it was read or written last
    int chosen = 0, only = -1;
    bool playing = false, building = false, tuneOld = true, wasOpen = false;
    juce::uint32 saveAt = 0, makeAt = 0, startedAt = 0;
    size_t loopSamples = 1;                      // one time round
    double rate = 48000;

    juce::TextButton playButton { "Play" }, buildButton { "Build up" }, examples { "Examples" }, help { "Formulas" }, clearAll { "Clear" }, tempo, useAll { "Add all to the beat" }, addLine { "+ Add a line" };
    ChoiceSwitch bars { { "1 bar", "2 bars", "4 bars" } };
    std::unique_ptr<Curves> curves;
    juce::Component list;
    juce::Viewport listView;
    std::vector<std::unique_ptr<Row>> rows;
    bool rowsMoved = false; // one of them needs another height
    std::unique_ptr<Details> details;
    juce::OwnedArray<juce::Slider> sliders;
    juce::Component::SafePointer<juce::TextEditor> lastTyped; // where the formula list writes to
    juce::Rectangle<int> sliderArea, aboutArea;
};
} // namespace bb::ui
