#pragma once

#include "engine/SongTime.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <map>
#include <memory>
#include <vector>

// VST3 effects in the mixer's slots (plan: Phase 9): each mixer strip and the master have a chain of
// them after the EQ. Made and prepared on the message thread; processed on the render thread.
namespace bb::engine
{
class PluginFx
{
public:
    explicit PluginFx (std::unique_ptr<juce::AudioPluginInstance> inst);
    juce::String uid; // the slot it is in (automation lanes name it)
    juce::AudioPluginInstance& instance() noexcept { return *plugin; }
    std::atomic<bool> bypass { false }; // the slot's switch: the dry sound, still delayed by the latency, so nothing shifts
    int latency() const noexcept { return plugin->getLatencySamples(); }
    // n <= 128 samples, in place; song: where the song is, late: how far behind it this sound is (seconds)
    void process (float* l, float* r, int n, const SongTime& song, double sampleRate, double late) noexcept;
    void reset(); // before another render: no tail left

private:
    PluginClock clock; // (it outlives the plug-in that asks it)
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;
    std::vector<float> dryL, dryR; // bypassed: the dry sound, delayed by the plug-in's latency
    int dryPos = 0;
};

struct FxChain
{
    std::vector<std::shared_ptr<PluginFx>> slots;
    int latency() const noexcept
    {
        int l = 0;
        for (auto& s : slots)
            l += s->latency();
        return l;
    }
    // through all of them; behind: samples the sound is late already
    void process (float* l, float* r, int n, const SongTime& song, double sampleRate, int behind) const noexcept
    {
        for (auto& s : slots)
        {
            s->process (l, r, n, song, sampleRate, behind / sampleRate);
            behind += s->latency();
        }
    }
};
// strip id (a channel's id, or "master") -> its effects; the app replaces the whole map
using FxChains = std::map<juce::String, FxChain>;
} // namespace bb::engine
