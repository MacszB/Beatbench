#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <vector>

namespace bb::model
{
// One entry of B.SOUNDS (data/sounds.json, extracted from the web app by
// tools/extract-sounds.mjs).
struct SoundInfo
{
    juce::String id, name, cat, kind, color, desc, tags, engine; // engine empty: a legacy sound
    juce::var params;  // `p`: the engine's parameters
    juce::var def;     // `def`: channel defaults mkCh spreads in (undefined when absent)
    int root = 60;
    double gain = 1.0; // `g`
    int order = 0;     // `ord`
    bool legacy() const { return engine.isEmpty(); }
};

class SoundCatalog
{
public:
    // Reads the sounds.json format; fails on anything else.
    static juce::Result fromJson (const juce::String& text, SoundCatalog& result);

    // The catalog built into this program (data/sounds.json at build time).
    static const SoundCatalog& builtIn();

    const SoundInfo* find (const juce::String& id) const; // B.SOUNDS[id]
    bool contains (const juce::String& id) const { return find (id) != nullptr; }
    const std::vector<SoundInfo>& all() const { return sounds; }

private:
    std::vector<SoundInfo> sounds;
    std::map<juce::String, size_t> byId;
};
} // namespace bb::model
