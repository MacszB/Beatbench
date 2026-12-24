#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// The library of free VST3 plug-ins (data/plugins.json, made by tools/make-plugins.py): what each one is good for,
// which genres it suits and where its maker offers it, and Beatbench's own picks for each genre.
namespace bb::model
{
struct FreePlugin
{
    juce::String id, name, maker, kind, what, page, license, note;
    juce::String account; // "none", "email", "account", "manager" (its maker's install program) or "ilok"
    juce::StringArray uses, genres, match; // match: the names it may show in the host
    bool instrument = false;
    // an open-source release file that Beatbench can install itself; empty url: only the maker's page
    juce::String url, sha256, version;
    juce::int64 bytes = 0;

    bool canInstall() const { return url.isNotEmpty(); }
    juce::String accountText() const;                                             // "No sign-up", "Free sign-up", ...
    bool isCalled (const juce::String& hostName, const juce::String& vendor) const; // is this installed plug-in the one?
};
struct PluginSet
{
    struct Pick
    {
        juce::String id, why;
    };
    juce::String id, title, genre, what; // genre: its tag, or empty (the basics, vocals, ...)
    std::vector<Pick> picks;
};

class FreePlugins
{
public:
    static const FreePlugins& builtIn();
    const std::vector<FreePlugin>& all() const noexcept { return plugins; }
    const std::vector<PluginSet>& sets() const noexcept { return groups; }
    const juce::StringArray& kinds() const noexcept { return kindNames; } // the ones in use, instruments first
    const FreePlugin* find (const juce::String& id) const;
    const PluginSet* set (const juce::String& id) const;
    const PluginSet* setIn (const juce::String& sentence) const; // the genre (or vocals, mixing) a sentence names, or null
    // every word of the query found in the name, maker, kind, uses, genres or what it does; best matches first
    std::vector<const FreePlugin*> search (const juce::String& query, const juce::String& kind = {}, const juce::String& genre = {}) const;
    static juce::String kindTitle (const juce::String& kind); // "eq" -> "EQ"

private:
    std::vector<FreePlugin> plugins;
    std::vector<PluginSet> groups;
    juce::StringArray kindNames;
};
} // namespace bb::model
