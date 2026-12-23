#pragma once

#include "sampler/SampleStore.h"

#include <juce_core/juce_core.h>

#include <map>
#include <mutex>
#include <set>

// The sampler's fit to tempo in Stretch mode (samples.js STR and its jobs): a sample (forwards or
// reversed) made k times longer without changing its pitch, with Signalsmith Stretch. Stretches are
// made in the background and kept (the newest 8); until one is ready, a stretch made for a nearby
// tempo, or the sample itself, stands in (resampled to fit).
namespace bb::sampler
{
class StretchCache
{
public:
    static StretchCache& shared();
    ~StretchCache();

    struct Result
    {
        double k = 1;
        double tempo = 1; // how much of k fits it to the tempo (the rest makes up for the pitch)
        std::vector<std::shared_ptr<const dsp::AudioData>> channels;
        double seconds = 0;
    };
    // the stretch if it is ready; otherwise it is asked for (made in the background) and null comes back
    std::shared_ptr<const Result> get (const Sample& s, bool reversed, double k, double tempo = 0); // (tempo 0: all of k)
    // the same for one part of it (samples [from, to)): a slice with a pitch of its own
    std::shared_ptr<const Result> getPart (const Sample& s, bool reversed, double k, int from, int to);
    // the ready stretch of this sample whose k is nearest, or null
    std::shared_ptr<const Result> nearest (const juce::String& sid, bool reversed, double k);
    // waits until every stretch asked for is made (before an export), at most `ms`
    void waitForAll (int ms = 30000);
    bool busy (const juce::String& sid);

    // the stretch itself (also for tests): channels made round(n * k) long
    static std::vector<std::vector<float>> stretch (const std::vector<const std::vector<float>*>& channels, double k, double sampleRate);

private:
    StretchCache();
    static juce::String keyOf (const juce::String& sid, bool reversed, double k);
    class Job;
    std::mutex lock;
    std::map<juce::String, std::shared_ptr<const Result>> ready;
    std::vector<juce::String> order; // oldest first
    std::map<juce::String, std::shared_ptr<const Result>> parts;
    std::vector<juce::String> partOrder;
    std::shared_ptr<const Result> find (std::map<juce::String, std::shared_ptr<const Result>>&, const juce::String& key, const Sample&, bool reversed, double k, int from, int to, double tempo = 0);
    std::set<juce::String> pending;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Stretch") };
};

// samples.js prepAll / smpWait: asks for every stretch the project's sampler channels need
void prepareStretches (const juce::var& project, bool wait);
} // namespace bb::sampler
