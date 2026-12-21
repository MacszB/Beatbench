#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

// VST3 plug-ins (plan: Phase 9). Each plug-in file is scanned by a helper process (bb-plugin-scan.exe)
// that loads it, creates each plug-in in it, prepares it and runs one block: a plug-in that crashes or
// hangs there only ends the helper, and is marked broken. What was found is kept in a catalogue file.
namespace bb::plugins
{
// The default places for VST3 plug-ins on Windows, then any folders of the user's.
juce::StringArray defaultFolders();
// every .vst3 in the folders (and below)
juce::StringArray findPluginFiles (const juce::StringArray& folders);

struct ScanResult
{
    juce::String path;
    std::vector<juce::PluginDescription> found;
    bool broken = false;
    juce::String why; // when broken: "crashed", "took too long", "no plug-ins in it", ...
};

// The helper's own work (bb-plugin-scan.exe <file>): prints <SCAN> XML with the descriptions found and
// returns 0. Crashes here are the point: they stay in the helper. Message thread.
int runScanHelper (const juce::String& pluginFile);

// Runs the helper on one file and reads what it printed.
ScanResult scanInHelper (const juce::File& helperExe, const juce::String& pluginFile, int timeoutMs = 30000);

// The known plug-ins and the broken files, kept in a file (XML) between runs.
class Catalog
{
public:
    explicit Catalog (juce::File file);
    void load();
    void save() const;

    juce::KnownPluginList& list() noexcept { return known; }
    const std::map<juce::String, juce::String>& broken() const noexcept { return brokenFiles; }
    std::vector<juce::PluginDescription> instruments() const;
    std::vector<juce::PluginDescription> effects() const;
    std::optional<juce::PluginDescription> find (const juce::String& identifier) const; // createIdentifierString()

    // Scans every plug-in file in the folders that changed since the last scan (all of them with
    // `full`); progress (done, total, file) after each. Any thread; returns how many plug-ins are known.
    int rescan (const juce::File& helperExe, const juce::StringArray& folders, bool full,
                const std::function<void (int, int, const juce::String&)>& progress = {});

private:
    juce::File file;
    juce::KnownPluginList known;
    std::map<juce::String, juce::String> brokenFiles;        // path -> why
    std::map<juce::String, juce::int64> scannedAt;           // path -> the file's time when scanned
    mutable std::recursive_mutex lock;
};
} // namespace bb::plugins
