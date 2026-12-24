#pragma once

#include <juce_core/juce_core.h>

#include <memory>

// Another program that runs without a window, at low priority (so the music doesn't stutter), and ends with this one,
// even when this one crashes.
namespace bb::platform
{
class HiddenProcess
{
public:
    virtual ~HiddenProcess() = default; // ends it
    virtual bool running() const = 0;
    // env: extra "NAME=value" lines; log: gets what it prints. Null when it can't start.
    static std::unique_ptr<HiddenProcess> start (const juce::File& program, const juce::StringArray& arguments, const juce::StringArray& env, const juce::File& log);
};
} // namespace bb::platform
