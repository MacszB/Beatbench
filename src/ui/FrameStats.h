#pragma once

#include <juce_graphics/juce_graphics.h>

#include <map>

// How long drawing takes, for --frames-selftest: each part's own paint, and the whole frame. Off unless that test runs.
namespace bb::ui
{
struct FrameStats
{
    struct Part { int count = 0; double ms = 0, longest = 0, begun = 0; };
    static inline bool on = false;
    static inline std::map<juce::String, Part> parts;
    static inline juce::Rectangle<int> area; // what the last frame drew
    static void begin (const juce::String& what)
    {
        if (on)
            parts[what].begun = juce::Time::getMillisecondCounterHiRes();
    }
    static void end (const juce::String& what)
    {
        if (! on)
            return;
        auto& p = parts[what];
        const double ms = juce::Time::getMillisecondCounterHiRes() - p.begun;
        ++p.count;
        p.ms += ms;
        p.longest = std::max (p.longest, ms);
    }
};
} // namespace bb::ui
