#include "engine/LinkedPlugins.h"

#include <algorithm>
#include <cmath>

namespace bb::engine
{
void LinkedPlugins::set (std::vector<One> all)
{
    for (auto& o : linked)
        if (std::none_of (all.begin(), all.end(), [&] (auto& n) { return n.plugin == o.plugin; }))
            o.plugin->removeListener (this);
    for (auto& n : all)
        if (find (n.plugin) == nullptr)
            n.plugin->addListener (this);
    linked.swap (all);
    const juce::ScopedLock l (lock);
    turned.clear();
    loaded.clear();
}

const LinkedPlugins::One* LinkedPlugins::find (const juce::AudioProcessor* p) const
{
    const auto it = std::find_if (linked.begin(), linked.end(), [p] (auto& o) { return o.plugin == p; });
    return it != linked.end() ? &*it : nullptr;
}

void LinkedPlugins::audioProcessorParameterChanged (juce::AudioProcessor* p, int index, float value)
{
    if (copying)
        return;
    {
        const juce::ScopedLock l (lock);
        turned[{ p, index }] = value;
    }
    triggerAsyncUpdate();
}

void LinkedPlugins::audioProcessorChanged (juce::AudioProcessor* p, const ChangeDetails& what)
{
    if (copying || ! (what.programChanged || what.nonParameterStateChanged))
        return;
    {
        const juce::ScopedLock l (lock);
        if (std::find (loaded.begin(), loaded.end(), p) == loaded.end())
            loaded.push_back (p);
    }
    triggerAsyncUpdate();
}

void LinkedPlugins::handleAsyncUpdate()
{
    decltype (turned) knobs;
    decltype (loaded) presets;
    {
        const juce::ScopedLock l (lock);
        knobs.swap (turned);
        presets.swap (loaded);
    }
    if (juce::Time::getMillisecondCounter() >= quietUntil)
        for (auto* p : presets)
            if (find (p) != nullptr)
            {
                copyAll (*p);
                break;
            }
    copying = true;
    for (auto& [which, value] : knobs)
        if (const auto* from = find (which.first))
            for (auto& o : linked)
                if (o.group == from->group && o.plugin != from->plugin)
                    if (auto* q = o.plugin->getParameters()[which.second]; q != nullptr && std::abs (q->getValue() - value) > 1e-5f)
                        q->setValueNotifyingHost (value); // (its own window follows too)
    copying = false;
}

void LinkedPlugins::copyAll (juce::AudioProcessor& from)
{
    const auto* mine = find (&from);
    if (mine == nullptr)
        return;
    juce::MemoryBlock state;
    from.getStateInformation (state);
    copying = true;
    for (auto& o : linked)
        if (o.group == mine->group && o.plugin != &from)
        {
            juce::MemoryBlock has;
            o.plugin->getStateInformation (has);
            if (has != state)
                o.plugin->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        }
    copying = false;
    quietUntil = juce::Time::getMillisecondCounter() + 500;
}
} // namespace bb::engine
