#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// Project files and backups (plan: Persistence).
// A .bbz project is a zip holding project.json (the web app's project JSON) and an audio/ folder for
// takes and samples the project uses. Open also takes a web app project (.json, or its bundle).
// Backups: shell.js B.backup, kept as files in a folder instead of localStorage.
namespace bb::model
{
// audio: more entries for the zip, as (path inside it, bytes), e.g. ("audio/<sid>.wav", ...)
juce::Result saveBbz (const juce::File& file, const juce::String& projectJson, const std::vector<std::pair<juce::String, juce::MemoryBlock>>& audio = {});

// The project JSON text in a .bbz or a plain JSON file (checked by readProjectText afterwards); with
// `audio`, a .bbz's audio/ entries come back too.
juce::Result loadProjectText (const juce::File& file, juce::String& json, std::vector<std::pair<juce::String, juce::MemoryBlock>>* audio = nullptr);

class Backups
{
public:
    explicit Backups (juce::File folder) : dir (std::move (folder)) {}

    struct Entry
    {
        juce::Time time;
        int patterns = 0, channels = 0;
        juce::File file;
    };
    std::vector<Entry> list() const; // newest first

    // B.backup: an automatic one is skipped when nothing changed since the newest; keeps the newest
    // `keep`. False when skipped or it could not be written.
    bool add (const juce::String& projectJson, int keep, bool manual);

private:
    juce::File dir;
};
} // namespace bb::model
