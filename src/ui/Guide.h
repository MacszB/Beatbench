#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Guide ids (the web app's data-g names): every control a tour or the assistant points at carries
// one, so the assistant's "guide" actions work unchanged. A component may carry several, separated
// by spaces.
namespace bb::ui
{
inline void guide (juce::Component& c, const juce::String& ids) { c.getProperties().set ("guide", ids); }
juce::Component* findGuide (juce::Component& root, const juce::String& id); // the first showing one
juce::String windowOfGuide (const juce::String& id); // assistant.js WIN_OF: rack, roll, list, mix, voc, sc, smp or empty

// A guided tour: a spotlight on each target in turn with a bubble of text, Next and Skip
// (assistant.js startTour / showStep / place). It sits over the whole window and lets clicks through
// everywhere except the bubble.
class TourOverlay final : public juce::Component, private juce::Timer
{
public:
    TourOverlay();
    // before each step: open the window the target is in (and anything else it needs)
    std::function<void (const juce::String& target)> prepare;
    std::function<juce::Component&()> root; // where to look for targets
    std::function<juce::Component* (const juce::String& target)> fallback; // when nothing carries the id (its window)
    void start (const juce::Array<juce::var>& steps);
    void end();
    bool isRunning() const { return ! steps.isEmpty(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void showStep();
    void place();
    juce::Array<juce::var> steps;
    int index = 0;
    juce::Component::SafePointer<juce::Component> target;
    juce::Rectangle<int> spot;
    struct Bubble final : juce::Component
    {
        juce::String text, count;
        juce::TextButton next { "Next" }, skip { "Skip" };
        Bubble();
        void paint (juce::Graphics&) override;
        void resized() override;
        int heightFor (int w) const;
    } bubble;
};
} // namespace bb::ui
