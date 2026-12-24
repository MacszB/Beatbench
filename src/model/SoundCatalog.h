#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <vector>

namespace bb::model
{
// One entry of B.SOUNDS (data/sounds.json, extracted from the web app by tools/extract-sounds.mjs),
// or a recorded instrument (data/instruments.json, made by tools/make-instruments.py).
struct SoundInfo
{
    juce::String id, name, cat, kind, color, desc, tags, engine; // engine empty: a legacy sound
    juce::var params;  // `p`: the engine's parameters
    juce::var def;     // `def`: channel defaults mkCh spreads in (undefined when absent)
    int root = 60;
    double gain = 1.0; // `g`
    int order = 0;     // `ord`
    bool legacy() const { return engine.isEmpty(); }
    bool organic() const { return engine == "real" && ! cat.startsWith ("Vocal "); } // played from recordings, not synthesized (the vocals come from a voice model)
};

// Which sounds to list: all of them, the synthesized ones, or the recorded ones.
enum class SoundNature { all, synthetic, organic };
inline bool fits (const SoundInfo& s, SoundNature n) { return n == SoundNature::all || s.organic() == (n == SoundNature::organic); }

// One entry of B.CATS: a category's name, colour and kind (drum or synth), in the web app's order.
struct SoundCategory
{
    juce::String name, color, kind, noun;
};

class SoundCatalog
{
public:
    // Reads the sounds.json format; fails on anything else.
    static juce::Result fromJson (const juce::String& text, SoundCatalog& result);

    // Adds the sounds of another file of that format, after these.
    juce::Result add (const juce::String& text);

    // The catalog built into this program (data/sounds.json, then data/instruments.json).
    static const SoundCatalog& builtIn();

    const SoundInfo* find (const juce::String& id) const; // B.SOUNDS[id]
    bool contains (const juce::String& id) const { return find (id) != nullptr; }
    const std::vector<SoundInfo>& all() const { return sounds; }
    const std::vector<SoundCategory>& categories() const { return cats; }
    std::vector<const SoundInfo*> inCategory (const juce::String& cat, SoundNature nature = SoundNature::all) const; // B.catIds, by `ord`
    // B.searchSounds: best matches first (the web app's scoring); "Category: words" keeps to that category.
    // B.shortName: the name without its category's noun ("Punchy Kick" -> "Punchy").
    juce::String shortName (const juce::String& id) const;
    // B.norm: lower case letters and digits only
    static juce::String norm (const juce::String& s);
    // (the old simple rule, kept for reference:) every word must appear in the name, category, tags or description;
    // names that start with the query come first.
    std::vector<const SoundInfo*> search (const juce::String& query, size_t limit = 500, SoundNature nature = SoundNature::all) const;

    // The built-in groove patterns (data/grooves.json, B.GROOVES).
    struct Groove
    {
        juce::String name, tag;
        double bpm = 120, swing = 0;
        std::vector<std::pair<juce::String, juce::String>> parts; // sound id -> "x---x---...", in file order
    };
    static const std::vector<Groove>& builtInGrooves();

private:
    std::vector<SoundInfo> sounds;
    std::vector<SoundCategory> cats;
    std::map<juce::String, size_t> byId;
};
} // namespace bb::model
