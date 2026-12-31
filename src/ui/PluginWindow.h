#pragma once

#include "ui/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

// A plug-in effect's own window, with a bar on top: on or off, what it affects, and a button to change that.
namespace bb::ui
{
class PluginWindow final : public juce::DocumentWindow
{
public:
    // (the editor belongs to the window from here on)
    PluginWindow (const juce::String& name, juce::AudioProcessorEditor* ed, std::function<juce::String()> where, std::function<void (juce::Component&)> change, std::function<bool()> isOn,
                  std::function<void()> flip, std::function<void()> closed)
        : DocumentWindow (name, juce::Colour (0xff1b1f26), DocumentWindow::closeButton), onClosed (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Content (ed, std::move (where), std::move (change), std::move (isOn), std::move (flip)), true);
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
        static constexpr int bar = 44;
        Content (juce::AudioProcessorEditor* e, std::function<juce::String()> w, std::function<void (juce::Component&)> c, std::function<bool()> i, std::function<void()> f)
            : ed (e), where (std::move (w)), change (std::move (c)), isOn (std::move (i)), flip (std::move (f))
        {
            button.setTooltip ("Pick one sound, several, one pattern only, or the whole song");
            power.setTooltip ("Off: you hear the sound without this plug-in");
            power.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5fd6bd).withAlpha (.45f));
            power.onClick = [this] { flip(); };
            addAndMakeVisible (power);
            button.onClick = [this] { change (button); };
            addAndMakeVisible (button);
            addAndMakeVisible (*ed);
            follow();
        }
        void follow() { setSize (std::max (400, ed->getWidth()), ed->getHeight() + bar); }
        void childBoundsChanged (juce::Component* c) override
        {
            if (c == ed.get())
                follow(); // (some plug-ins change their own size)
        }
        void resized() override
        {
            power.setButtonText (isOn() ? "On" : "Off");
            power.setToggleState (isOn(), juce::dontSendNotification);
            power.setBounds (8, 8, 48, bar - 16);
            button.setBounds (getWidth() - 98, 8, 90, bar - 16);
            ed->setTopLeftPosition ((getWidth() - ed->getWidth()) / 2, bar);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff1b1f26));
            g.setColour (colours::ink);
            g.setFont (font (Face::interMedium, 13.5f));
            g.drawFittedText ("Affects " + where(), 68, 0, getWidth() - 176, bar, juce::Justification::centredLeft, 2, 1.0f);
        }
        std::unique_ptr<juce::AudioProcessorEditor> ed;
        std::function<juce::String()> where;
        std::function<void (juce::Component&)> change;
        std::function<bool()> isOn;
        std::function<void()> flip;
        juce::TextButton button { "Change..." }, power;
    };
    std::function<void()> onClosed;
};
} // namespace bb::ui
