#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <memory>
#include <vector>

// The same plug-in in several places with the same settings: a knob turned in one is turned in the others. Message thread
// (a plug-in may tell of a change from any thread).
namespace bb::engine
{
class LinkedPlugins final : private juce::AudioProcessorListener, private juce::AsyncUpdater
{
public:
    struct One
    {
        juce::String group;
        juce::AudioProcessor* plugin = nullptr;
        std::shared_ptr<void> keep; // it lives while it is linked
    };
    ~LinkedPlugins() override { set ({}); }
    void set (std::vector<One> all); // only the ones to be kept alike
    void copyAll (juce::AudioProcessor& from); // everything about it, also what isn't a knob (a sample, a curve)
    void flushForTest() { handleUpdateNowIfNeeded(); }

private:
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override;
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;
    void handleAsyncUpdate() override;
    const One* find (const juce::AudioProcessor*) const;

    std::vector<One> linked;
    juce::CriticalSection lock;
    std::map<std::pair<juce::AudioProcessor*, int>, float> turned;
    std::vector<juce::AudioProcessor*> loaded; // a preset was picked in these
    std::atomic<bool> copying { false };
    juce::uint32 quietUntil = 0; // (what a plug-in says right after a copy is only its echo)
};
} // namespace bb::engine
