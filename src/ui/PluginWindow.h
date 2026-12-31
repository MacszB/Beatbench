#pragma once

#include "ui/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

// A plug-in effect's own window, with a bar on top that says where it plays and lets you change it.
namespace bb::ui
{
class PluginWindow final : public juce::DocumentWindow
{
public:
    // (the editor belongs to the window from here on)
    PluginWindow (const juce::String& name, juce::AudioProcessorEditor* ed, std::function<juce::String()> where, std::function<void (juce::Component&)> change, std::function<void()> closed)
        : DocumentWindow (name, juce::Colour (0xff1b1f26), DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Content (ed, std::move (where), std::move (change)), true);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void refresh() // where it plays changed
    {
        if (auto* c = getContentComponent())
        {
            c->resized();
            c->repaint();
        }
    }
    void closeButtonPressed() override { onClosed(); }

private:
    struct Content final : juce::Component
    {
        static constexpr int bar = 36;
        Content (juce::AudioProcessorEditor* e, std::function<juce::String()> w, std::function<void (juce::Component&)> c) : ed (e), where (std::move (w)), change (std::move (c))
        {
            button.setTooltip ("Put this plug-in on other channels, or on the whole song");
            button.onClick = [this] { change (button); };
            addAndMakeVisible (button);
            addAndMakeVisible (*ed);
            follow();
        }
        void follow() { setSize (std::max (320, ed->getWidth()), ed->getHeight() + bar); }
        void childBoundsChanged (juce::Component* c) override
        {
            if (c == ed.get())
                follow(); // (some plug-ins change their own size)
        }
        void resized() override
        {
            button.setBounds (getWidth() - 128, 4, 122, bar - 8);
            ed->setTopLeftPosition ((getWidth() - ed->getWidth()) / 2, bar);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff1b1f26));
            g.setColour (colours::ink);
            g.setFont (font (Face::interMedium, 13.5f));
            g.drawText ("On: " + where(), 10, 0, getWidth() - 146, bar, juce::Justification::centredLeft, true);
        }
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        std::function<juce::String()> where;
        std::function<void (juce::Component&)> change;
        juce::TextButton button { "Where it plays..." };
    };
    std::function<void()> onClosed;
};
} // namespace bb::ui
