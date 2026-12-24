#pragma once

#include "dsp/BufferSource.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <vector>

// The recorded instruments' sound (data/instruments.json lists them, assets/instruments.zip holds the recordings as
// Ogg Vorbis, built into the program as a resource; tools/make-instruments.py makes both).
namespace bb::engine
{
class Instruments
{
public:
    static Instruments& shared();

    // One recording, decoded. Decodes it here when it hasn't been yet (some milliseconds), so a project's own are
    // made ready ahead with prepare(). Null when it doesn't exist. Any thread.
    std::shared_ptr<const dsp::AudioData> find (const juce::String& file);

    // Decodes in the background every recording the project's channels play, and keeps those; others that were heard
    // (previews) stay only while there is room.
    void prepare (const juce::var& project);
    // Waits until that is done (exports and tests).
    void finish();

    // Ends the background work. For whoever called prepare(), before the program ends: threads left to the end of
    // the program (after main) can crash it on a busy computer. The same thread as prepare().
    void close();

    // How many recordings the program holds, and how much decoded sound is kept now.
    int count();
    size_t bytesHeld();

private:
    Instruments();
    void trim(); // with the lock held

    struct Held
    {
        std::shared_ptr<const dsp::AudioData> data;
        juce::uint32 used = 0;
    };
    juce::CriticalSection lock, zipLock;
    std::vector<std::unique_ptr<juce::ZipFile>> zips;
    std::map<juce::String, Held> held;
    std::set<juce::String> wanted; // the project's recordings
    std::atomic<int> generation { 0 };
    std::unique_ptr<juce::ThreadPool> pool; // made by the first prepare() that needs it, gone after close()
};
} // namespace bb::engine
