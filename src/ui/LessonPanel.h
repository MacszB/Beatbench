#pragma once

#include "assistant/Lesson.h"
#include "model/ProjectState.h"
#include "ui/Guide.h"

#include <map>

// The tutorial's card (assistant/Lesson.h): the step, what to do with ticks, and rings around the
// controls to use. It lies over the whole window; clicks go through everywhere but on the card, so
// the user does everything in the real windows. A closed window isn't opened for them: the ring goes
// to the button that opens it.
namespace bb::ui
{
class LessonPanel final : public juce::Component, private juce::Timer
{
public:
    explicit LessonPanel (model::ProjectState& state);
    std::function<juce::Component&()> root;                                 // where the controls are
    std::function<assistant::LessonUi()> ui;                                // which windows are open, whether it plays
    std::function<void (const juce::Array<juce::var>& actions)> runExample; // "Show me"
    std::function<void (const juce::String& genre, int step)> onPlace;      // to remember it (empty: finished)

    std::function<juce::Rectangle<int>()> home; // where the card lives (the top of the assistant's dock); empty: it finds a place
    std::function<void (int height)> onHome;    // the room it takes there (0: none)

    void choose (const juce::String& lastGenre = {}, int lastStep = 0); // the genres as buttons
    void start (const juce::String& genre, int step = 0);
    void end();
    bool isRunning() const { return picking || ! lesson.steps.empty(); }

    void paint (juce::Graphics&) override;
    void resized() override { place (true); }

    // for the self-test
    int stepIndex() const { return index; }
    int stepCount() const { return static_cast<int> (lesson.steps.size()); }
    bool stepDone() const { return progress.complete(); }
    int partIndex() const { return progress.current(); }
    juce::Rectangle<int> ring() const { return spot; }
    juce::Rectangle<int> cardBounds() const { return card.getBounds(); }
    juce::String pointsAt() const { return pointing; }
    int outlines() const { return static_cast<int> (cells.size()); }
    void showMe();
    void go (int step);
    void tick() { timerCallback(); }

private:
    void timerCallback() override;
    void place (bool force);
    void follow (bool reveal = false); // the ring and outlines to where the controls are now
    int cardWidth() const;
    juce::String targetNow (bool& windowClosed) const;

    struct Card final : juce::Component
    {
        LessonPanel& o;
        juce::TextButton back { "Back" }, show { "Show me" }, next { "Next" }, close { "x" }, small { "-" };
        juce::OwnedArray<juce::TextButton> genres;
        juce::ComponentDragger dragger;
        bool compact = false;                    // only what to do now
        std::vector<juce::Rectangle<int>> lines; // the parts, to click
        explicit Card (LessonPanel&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        int layout (juce::Graphics*, bool small); // draws (or only measures) and returns the height
    };

    model::ProjectState& state;
    assistant::Lesson lesson;
    assistant::LessonProgress progress;
    int index = 0;
    bool picking = false, moved = false, wide = false;
    juce::String pointing, revealed, resumeGenre;
    int resumeStep = 0;
    juce::Rectangle<int> spot, placedFor;    // placedFor: where it was when the card was placed
    struct Cell // a suggested step or note, and the windows in front of it (it is drawn behind them)
    {
        juce::Rectangle<int> area;
        std::vector<juce::Rectangle<int>> covers;
        bool operator== (const Cell&) const = default;
    };
    std::vector<Cell> cells;
    bool behind (const juce::String& hint) const; // most of its outlines are under another window
    // The step's suggestions so far: they stay until the next step, also when their line is ticked. Notes
    // show while the channel they are for is the one in the piano roll.
    juce::StringArray hints;
    std::map<size_t, juce::String> hintChannel;
    void findHints();
    juce::String shown;                      // what the card shows (it is laid out again when that changes)
    Card card { *this };
    // every frame, just before it is drawn: they move together with a window that is dragged
    juce::VBlankAttachment frames { this, [this] { if (isVisible() && ! picking) follow(); } };
};
} // namespace bb::ui
