#pragma once

#include <juce_core/juce_core.h>

// Where the engine's time goes, part by part: off unless a benchmark turns it on (one clock read per part
// per quantum when on). The performance test reports it.
namespace bb::engine::prof
{
enum Part { voices, samplers, plugins, strips, reverb, delay, master, count };
inline const char* const names[] { "voices", "samplers", "plug-ins", "strips", "reverb", "delay", "master" };
inline bool on = false;
inline double ms[count] {};

struct Scope
{
    explicit Scope (Part p) noexcept : part (p), t0 (on ? juce::Time::getHighResolutionTicks() : 0) {}
    ~Scope() { if (on) ms[part] += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000; }
    Part part;
    juce::int64 t0;
};
}
