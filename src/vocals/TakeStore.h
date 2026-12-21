#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <mutex>
#include <vector>

// Vocal takes' audio (vocals.js TK and its IndexedDB store): a take's recording as it came in (mono,
// float) and the room sound from its count-in (`pre`, for noise clean-up), by take id. On disk as 32-bit
// float WAVs in <folder>\<id>.wav and <id>.pre.wav. The project names takes (S.takes); the audio is here.
namespace bb::vocals
{
struct TakeAudio
{
    std::vector<float> raw, pre;
    std::vector<float> right; // a processed take with harmonies: its right side (raw is the left)
    double sampleRate = 48000;
    double seconds() const noexcept { return raw.size() / sampleRate; }
};

class TakeStore
{
public:
    static TakeStore& shared();
    TakeStore() = default;
    explicit TakeStore (juce::File folder) { setFolder (std::move (folder)); }
    void setFolder (juce::File folder);

    // right: a stereo recording's right side (an audio track's), kept beside it as <id>.right.wav
    bool put (const juce::String& id, std::vector<float> raw, double sampleRate, std::vector<float> pre = {}, std::vector<float> right = {});
    std::shared_ptr<const TakeAudio> find (const juce::String& id); // loads from disk; null when missing
    void remove (const juce::String& id);
    juce::File fileFor (const juce::String& id, bool pre = false) const;
    juce::File rightFileFor (const juce::String& id) const;

    // vocals.js vocBundle / loadBundle: [{id, sr, raw: base64 of 16-bit, pre}]
    juce::var pack (const juce::StringArray& ids);
    int unpack (const juce::var& list);
    static juce::String toBase64 (const std::vector<float>& x);
    static std::vector<float> fromBase64 (const juce::String& s);

private:
    mutable std::recursive_mutex lock;
    juce::File dir;
    std::map<juce::String, std::shared_ptr<const TakeAudio>> memory;
};
} // namespace bb::vocals
