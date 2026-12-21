#pragma once

#include "dsp/PitchTrack.h"
#include <array>
#include <functional>
#include <optional>
#include "dsp/VocalDsp.h"
#include "vocals/TakeStore.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <deque>
#include <map>
#include <mutex>

// The vocal processing queue (vocals.js want / pump): each take is cleaned up (when the track's clean-up
// is on), its notes are found, then it is tuned and given its effects, on a background thread. While a
// take is being processed it plays its previous version, or the recording as it came in. The settings
// are read from the project on the message thread (want); the worker never touches the project.
namespace bb::vocals
{
// the 12 notes auto-tune may land on (vocals.js maskOf)
std::array<bool, 12> maskOf (const juce::var& project, const juce::var& channel);
// everything a take's processed sound depends on (vocals.js keyOf)
juce::String processKey (const juce::var& project, const juce::var& take);

class VocalProcessor : private juce::Thread
{
public:
    static VocalProcessor& shared();
    VocalProcessor();
    ~VocalProcessor() override;

    // what a take plays: processed (mono raw and, with harmonies, a right side), or as recorded. Any thread.
    std::shared_ptr<const TakeAudio> audioFor (const juce::String& takeId);
    // Hold for original: every take plays as it came in
    std::atomic<bool> bypass { false };

    // message thread: queue the takes whose settings changed (a take first, when given)
    void update (const juce::var& project, const juce::String& first = {});
    std::function<void (const juce::String& status)> onStatus; // message thread; empty when done
    std::function<void()> onProcessed;                          // message thread, after a take is done

    struct Info
    {
        dsp::vdsp::CleanInfo clean;
        dsp::vdsp::Curve curve;
        dsp::PitchTrack pitch;
    };
    std::optional<Info> info (const juce::String& takeId); // for the pitch graph

private:
    void run() override;
    struct Job
    {
        juce::String id, name, key, cleanKey;
        bool cleanOn = false;
        dsp::vdsp::CleanOptions clean;
        dsp::vdsp::Tune tune;
        dsp::vdsp::Fx fx;
        dsp::vdsp::Harm harm;
        double breath = 0;
        std::array<bool, 12> mask {};
        std::vector<dsp::vdsp::Edit> edits;
    };
    struct Entry
    {
        juce::String cleanKey, key;
        std::vector<float> clean;
        dsp::vdsp::CleanInfo cleanInfo;
        std::optional<dsp::PitchTrack> an;
        std::shared_ptr<const TakeAudio> proc;
        dsp::vdsp::Curve curve;
    };
    std::mutex lock;
    std::deque<Job> queue;
    std::map<juce::String, Entry> entries;
    std::map<juce::String, juce::String> wanted; // take id -> the key last queued
};
} // namespace bb::vocals
