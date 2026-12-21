#pragma once

#include "dsp/BufferSource.h"

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <mutex>
#include <vector>

// samples.js: the sounds you bring in, kept as 16-bit audio under an id made from the sound itself
// (hashPCM, the same id the web app gives the same audio), so a sound imported twice is kept once.
// A project only names the samples its sampler channels play. On disk: <folder>\<sid>.wav plus
// index.json with the names. In memory: each channel as its own mono AudioData (a voice plays one
// side), forwards and, made when first asked for, reversed.
namespace bb::sampler
{
struct Sample
{
    juce::String sid, name;
    double sampleRate = 44100;
    int length = 0;
    float peak = 0;
    std::vector<std::shared_ptr<const dsp::AudioData>> channels; // mono, one per channel (1 or 2)
    // blocks of 256: min and max per channel (the waveform and fast peaks), samples.js view()
    static constexpr int block = 256;
    std::vector<std::vector<float>> blockMin, blockMax;
    double seconds() const noexcept { return length / sampleRate; }
};

class SampleStore
{
public:
    // The app's store (its folder is set at start); tests make their own.
    static SampleStore& shared();

    SampleStore() = default;
    explicit SampleStore (juce::File folder) { setFolder (std::move (folder)); }
    void setFolder (juce::File folder);
    juce::File folder() const;

    // B.smpStore: up to two channels (two the same are kept as one), as 16-bit; returns the id.
    juce::String store (std::vector<std::vector<float>> channels, double sampleRate, const juce::String& name);

    // The sample (loading it from disk if needed), or nullptr when it is missing.
    std::shared_ptr<const Sample> find (const juce::String& sid, bool reversed = false);
    bool has (const juce::String& sid);
    juce::StringArray ids() const; // every sample on disk

    // Moving samples between copies (samples.js smpPack / smpUnpack): [{id, name, sr, ch: [base64 of
    // little-endian 16-bit]}], as project bundles and My sounds backups carry them.
    juce::var pack (const juce::StringArray& sids);
    int unpack (const juce::var& list);

    // The sample's file on disk (for .bbz projects) and name; addWav keeps a sample carried in a file
    // (a .bbz) when it is not here yet.
    juce::File fileFor (const juce::String& sid) const;
    juce::String nameOf (const juce::String& sid) const;
    bool addWav (const juce::String& sid, const juce::String& name, const juce::MemoryBlock& wav);

    // Deletes a sample from disk and memory (Free up space).
    void remove (const juce::String& sid);

    static juce::String hashPCM (const std::vector<std::vector<int16_t>>& channels, int sampleRate);
    static std::vector<int16_t> toInt16 (const std::vector<float>& x);

private:
    std::shared_ptr<Sample> make (const juce::String& sid, const juce::String& name, double sr, const std::vector<std::vector<int16_t>>& ints) const;
    bool write (const juce::String& sid, const juce::String& name, double sr, const std::vector<std::vector<int16_t>>& ints);
    std::shared_ptr<const Sample> load (const juce::String& sid);
    void saveIndex();

    mutable std::recursive_mutex lock;
    juce::File dir;
    juce::DynamicObject::Ptr names = new juce::DynamicObject();
    std::map<juce::String, std::shared_ptr<const Sample>> memory, reversedMemory;
    std::map<juce::String, bool> missing;
};
} // namespace bb::sampler
