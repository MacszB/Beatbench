#pragma once

#include "io/PluginInstall.h"
#include "model/FreePlugins.h"
#include "plugins/PluginScan.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <deque>
#include <mutex>
#include <thread>

// Free plug-ins: the library (model/FreePlugins) with Beatbench's picks for each genre, search, what each one is for,
// its maker's page, and for open-source ones Install.
namespace bb::ui
{
// Installs plug-ins one after another in the background; lives in the app, so closing the window stops nothing.
class PluginInstaller final : private juce::AsyncUpdater
{
public:
    // file: where it notes what it installed (to remove it again)
    PluginInstaller (juce::File folder, juce::File file);
    ~PluginInstaller() override;
    void install (const model::FreePlugin& p);
    void cancel (const juce::String& id);
    juce::Result remove (const juce::String& id);         // to the Recycle Bin
    bool installedHere (const juce::String& id) const;    // by Beatbench, and still there
    juce::String versionHere (const juce::String& id) const;
    juce::String state (const juce::String& id) const;    // "Waiting...", "Downloading 40%", or empty
    juce::String failure (const juce::String& id) const;  // why the last try failed, or empty
    std::function<void()> onChange;                       // message thread
    std::function<void (const juce::String& name)> onInstalled;

private:
    void handleAsyncUpdate() override;
    void run();
    juce::var notes() const;

    const juce::File folder, noteFile;
    mutable std::mutex lock;
    std::deque<model::FreePlugin> queue; // the first is being installed
    std::map<juce::String, juce::String> failed;
    juce::StringArray finished;
    double progress = 0;
    std::atomic<bool> stop { false }, quitting { false }, running { false };
    std::thread worker;
};

struct FreePluginsHost
{
    plugins::Catalog* catalog = nullptr;
    PluginInstaller* installer = nullptr;
    std::function<void (const juce::String& pluginId, bool instrument)> add; // into the song
    std::function<void()> rescan;
    std::function<bool()> scanning;
};
// Shows the window (one at a time), at a set (a genre, "vocals", "start", ...) or at the first one
juce::Component* showFreePlugins (juce::Component* parent, const FreePluginsHost& host, const juce::String& set = {}, const juce::String& search = {});
} // namespace bb::ui
