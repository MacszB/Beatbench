#pragma once

#include <juce_core/juce_core.h>

#include <utility>
#include <vector>

// Where startup time goes (--startup-selftest prints these): a name and the time it was reached.
namespace bb::app
{
inline std::vector<std::pair<juce::String, juce::int64>>& startupMarks()
{
    static std::vector<std::pair<juce::String, juce::int64>> marks;
    return marks;
}
inline void startupMark (const char* name) { startupMarks().emplace_back (name, juce::Time::currentTimeMillis()); }
} // namespace bb::app
