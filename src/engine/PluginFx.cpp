#include "engine/PluginFx.h"

#include <algorithm>

namespace bb::engine
{
PluginFx::PluginFx (std::unique_ptr<juce::AudioPluginInstance> inst) : plugin (std::move (inst))
{
    buf.setSize (std::max (2, std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels())), 128);
    midi.ensureSize (256);
    plugin->setPlayHead (&clock);
    dryL.assign (1 << 15, 0.0f);
    dryR.assign (1 << 15, 0.0f);
}

void PluginFx::reset()
{
    std::fill (dryL.begin(), dryL.end(), 0.0f);
    std::fill (dryR.begin(), dryR.end(), 0.0f);
    plugin->reset();
}

void PluginFx::process (float* l, float* r, int n, const SongTime& song, double sampleRate, double late) noexcept
{
    // the dry sound always goes through the delay line, so switching bypass on and off never jumps
    const int mask = (1 << 15) - 1, d = std::clamp (latency(), 0, mask);
    if (bypass.load (std::memory_order_relaxed))
    {
        for (int i = 0; i < n; ++i)
        {
            dryL[static_cast<size_t> (dryPos)] = l[i];
            dryR[static_cast<size_t> (dryPos)] = r[i];
            const auto k = static_cast<size_t> ((dryPos - d) & mask);
            l[i] = dryL[k];
            r[i] = dryR[k];
            dryPos = (dryPos + 1) & mask;
        }
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        dryL[static_cast<size_t> (dryPos)] = l[i];
        dryR[static_cast<size_t> (dryPos)] = r[i];
        dryPos = (dryPos + 1) & mask;
    }
    buf.setSize (buf.getNumChannels(), n, false, false, true);
    buf.clear();
    buf.copyFrom (0, 0, l, n);
    buf.copyFrom (1, 0, r, n);
    midi.clear();
    clock.now = song.at (sampleRate, late);
    plugin->processBlock (buf, midi);
    std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, l);
    std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, r);
}
} // namespace bb::engine
