#pragma once

#include "model/Settings.h"
#include "plugins/PluginScan.h"

#include <juce_gui_basics/juce_gui_basics.h>

// Settings > Plugins (plan: Phase 9): where Beatbench looks for VST3 plug-ins (the usual folders and
// your own), Scan and Full rescan with progress, the plug-ins found and the files that failed.
namespace bb::ui
{
class PluginsPanel final : public juce::Component, private juce::Timer
{
public:
    // scanning lives in the app (it outlives this panel): these ask it to start and say how it is going
    struct Host
    {
        plugins::Catalog* catalog = nullptr;
        std::function<void (bool full)> scan;
        std::function<bool()> scanning;
        std::function<juce::String()> status;
        std::function<void()> findFree; // the window with the free plug-ins
    };
    PluginsPanel (model::Settings& settings, Host host);
    ~PluginsPanel() override;
    std::function<void()> onHeightChange;
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::StringArray folders() const; // yours (the usual ones are always searched)
    model::Settings& settings;
    Host host;
    juce::TextButton scan { "Scan for plug-ins" }, full { "Full rescan" }, addFolder { "Add folder..." }, free { "Find free plug-ins..." };
    juce::OwnedArray<juce::TextButton> removeButtons;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::StringArray lines; // what the list shows
    bool wasScanning = false;
};
} // namespace bb::ui
