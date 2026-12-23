#pragma once

#include "model/Settings.h"
#include "ui/PluginsPanel.h"
#include "ui/Theme.h"

#include <functional>

// The Settings window (settings.js): a dialog over the app with a search box and the ten sections
// on the left, the chosen section's settings on the right, each with the web app's label, help and
// control (segmented buttons, switch, slider, colour swatches). Searching lists matches from every
// section. Esc or the close button closes it.
namespace bb::ui
{
class SettingsPanel final : public juce::Component
{
public:
    explicit SettingsPanel (model::Settings& settings);
    std::function<void()> onClose, onAudioSettings, onResetLayout, onAssistantChange, onCheckUpdates;
    PluginsPanel::Host pluginHost; // Settings > Plug-ins: the app's catalogue and scanning
    void showSection (const juce::String& id);
    void refresh(); // after a change made elsewhere
    void searchForTest (const juce::String& q) { search.setText (q, false); rebuild(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override; // outside the dialog closes it

private:
    juce::Rectangle<int> dialogBounds() const;
    void rebuild();
    std::unique_ptr<juce::Component> makeRow (const model::Settings::Item& item);

    model::Settings& settings;
    juce::String section = "ui";
    juce::TextEditor search;
    juce::OwnedArray<juce::Component> sectionButtons; // the sidebar's entries (icon, name; the open one marked)
    juce::TextButton closeButton { juce::CharPointer_UTF8 ("\xc3\x97") };
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<juce::Component> rows, cards;
    static constexpr int sideW = 230, headH = 96; // the sidebar's width; the section header's height
};

// A short notice at the bottom of the workspace (shell.js B.toast), with an optional Undo, that
// goes away by itself after a few seconds.
class Toast final : public juce::Component, private juce::Timer
{
public:
    Toast();
    void show (const juce::String& text, std::function<void()> action = {}, const juce::String& actionName = "Undo"); // a longer text stays longer
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String message;
    juce::TextButton undoButton { "Undo" };
    std::function<void()> undoAction;
};
} // namespace bb::ui
