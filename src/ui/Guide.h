#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

// Guide ids (the web app's data-g names): every control a tour or the assistant points at carries
// one, so the assistant's "guide" actions work unchanged. A component may carry several, separated
// by spaces.
namespace bb::ui
{
inline void guide (juce::Component& c, const juce::String& ids) { c.getProperties().set ("guide", ids); }
juce::Component* findGuide (juce::Component& root, const juce::String& id); // the first showing one
juce::String windowOfGuide (const juce::String& id); // assistant.js WIN_OF: rack, roll, list, mix, voc, sc, smp or empty

// A view that draws its own controls (the rack, the piano roll, the mixer, the browser) says where one is:
// "rack-length", "rack-name:<channel>", "browser-cat:Kicks"... in its own coordinates; empty: it isn't here.
class SpotSource
{
public:
    virtual ~SpotSource() = default;
    virtual std::vector<juce::Rectangle<int>> spotsFor (const juce::String& id, bool reveal) = 0; // reveal: scroll to it first
};
struct Spot
{
    juce::Component::SafePointer<juce::Component> in;
    std::vector<juce::Rectangle<int>> areas; // in its coordinates
};
Spot findSpot (juce::Component& root, const juce::String& id, bool reveal = false); // exact if a view knows it, else the tagged component
juce::Rectangle<int> visiblePart (juce::Component& in, juce::Rectangle<int> area, juce::Component& overlay); // in the overlay, what isn't scrolled away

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
    juce::Rectangle<int> area; // what to point at in it
    void find (const juce::String& id, bool reveal);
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
    juce::VBlankAttachment frames { this, [this] { if (isRunning()) follow(); } }; // it moves together with a dragged window
    void follow();
};
} // namespace bb::ui
