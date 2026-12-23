#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <set>
#include <vector>

// The tutorial (Beatbench Native): making a beat in a genre, step by step. Each step says what to do and
// where to click, and sees in the project when it is done; the sounds and the notes are the user's own
// choice (what the genre usually does is shown as a suggestion). The panel that shows it is ui/LessonPanel.
namespace bb::assistant
{
// what the checks need to know besides the project
struct LessonUi
{
    std::set<juce::String> open; // windows: rack roll list mix voc sc smp, and browser
    bool playing = false;
};

struct LessonPart
{
    juce::String text;                                                   // what to do (**bold**)
    std::function<juce::String (const juce::var& S)> target;             // the guide id to point at now
    std::function<bool (const juce::var& S, const LessonUi&)> done;      // null: only the user ticks it
    std::function<juce::Array<juce::var> (const juce::var& S)> example;  // "Show me": actions that do it
    // a choice of the user's (a sound): done when this changes, so one that was already there can be swapped
    std::function<juce::String (const juce::var& S)> choice;
};
struct LessonStep
{
    juce::String title, why;
    std::vector<LessonPart> parts;
};
struct Lesson
{
    juce::String genre, title; // "house", "House"
    std::vector<LessonStep> steps;
};

struct LessonGenre
{
    juce::String id, title;
};
const std::vector<LessonGenre>& lessonGenres();
juce::String lessonGenreIn (const juce::String& text); // the genre a message names, or empty
Lesson makeLesson (const juce::String& genreId);        // (an unknown one: the first)

// how far the user is in one step: which parts are done, and which is next
class LessonProgress
{
public:
    void begin (const LessonStep& step, const juce::var& S);
    void update (const LessonStep& step, const juce::var& S, const LessonUi& ui);
    void tick (size_t part) { if (part < ticked.size()) ticked[part] = ! ticked[part]; }
    bool isDone (size_t part) const { return part < ticked.size() && ticked[part]; }
    int current() const; // the first part not done, or -1
    bool complete() const { return current() < 0; }

private:
    std::vector<bool> ticked;
    std::vector<juce::String> before; // the choices as they were when the step began
};
} // namespace bb::assistant
