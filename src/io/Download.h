#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>

// Fetches one file whose size and SHA-256 are known beforehand (the offline AI, open-source plugins). A download that
// was cut off goes on where it stopped; a file that isn't exactly the expected one is thrown away.
namespace bb::io
{
struct FileOffer
{
    juce::String url;    // https only
    juce::String sha256; // lower case hex
    juce::int64 bytes = 0;
};
// waits until it is done (not on the message thread); progress: 0 to 1, then "checking"
juce::Result download (const FileOffer& offer, const juce::File& target, const std::atomic<bool>& stop, const std::function<void (double, bool checking)>& progress);
juce::String sha256Of (const juce::File& f, const std::atomic<bool>& stop);
} // namespace bb::io
