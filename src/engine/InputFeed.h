#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <vector>

// An armed audio track's input (Input 1, Input 2 or both), from the audio callback to the render thread,
// which plays it through the track's strip (and its effects). Lock-free; one writer, one reader.
namespace bb::engine
{
struct InputFeed
{
    std::atomic<int> mode { 0 }; // 0 off, 1 Input 1, 2 Input 2, 3 both (stereo)
    juce::AbstractFifo fifo { 16384 };
    std::vector<float> l = std::vector<float> (16384, 0.0f), r = std::vector<float> (16384, 0.0f);

    // audio thread
    void write (const float* a, const float* b, int n) noexcept
    {
        const int m = mode.load (std::memory_order_relaxed);
        if (m == 0)
            return;
        const float* x = m == 2 ? b : a;
        const float* y = m == 3 ? b : x;
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i)
        {
            l[static_cast<size_t> (s1 + i)] = x != nullptr ? x[i] : 0.0f;
            r[static_cast<size_t> (s1 + i)] = y != nullptr ? y[i] : 0.0f;
        }
        for (int i = 0; i < n2; ++i)
        {
            l[static_cast<size_t> (s2 + i)] = x != nullptr ? x[n1 + i] : 0.0f;
            r[static_cast<size_t> (s2 + i)] = y != nullptr ? y[n1 + i] : 0.0f;
        }
        fifo.finishedWrite (n1 + n2);
    }
};
} // namespace bb::engine
