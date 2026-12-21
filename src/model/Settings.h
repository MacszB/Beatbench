#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <vector>

// The app's settings (the web app's B.CFG0 / B.cfg / B.setCfg, plus the few it keeps in B.L), with
// the Settings window's description of each (settings.js ITEMS, SECS, ACCENTS, KEYS), all from
// data/settings.json (tools/extract-settings.mjs). Values the user changed are saved to a file.
namespace bb::model
{
class Settings
{
public:
    struct Item
    {
        juce::String sec, key, label, help, type, text;
        juce::Array<std::pair<juce::var, juce::String>> opts; // seg: value, label
        double min = 0, max = 1, step = 1;                     // range
        bool test = false;                                     // seg with a Test button
    };
    struct Section { juce::String id, name; };
    struct Accent { juce::String id, name; juce::String color; };
    struct Shortcut { juce::StringArray keys; juce::String what; };
    struct ShortcutGroup { juce::String group; std::vector<Shortcut> list; };

    // Reads the built-in description; values from `file` if it exists (and saves there).
    explicit Settings (juce::File file = {});

    juce::var get (const juce::String& key) const; // the user's value, else the default
    void set (const juce::String& key, const juce::var& value);
    void resetAll();
    void detach() { file = juce::File(); } // keep the values, never write them (the self-tests)
    std::function<void (const juce::String& key)> onChange; // "*" after resetAll

    const std::vector<Section>& sections() const noexcept { return secs; }
    const std::vector<Item>& items() const noexcept { return all; }
    const std::vector<Accent>& accents() const noexcept { return accentList; }
    const std::vector<ShortcutGroup>& shortcuts() const noexcept { return keys; }
    juce::String accentColour() const; // "#5fd6bd" for the chosen accent
    static juce::String format (const Item& item, const juce::var& value); // a range's value as text

private:
    void save() const;
    juce::File file;
    juce::NamedValueSet defaults, values;
    std::vector<Section> secs;
    std::vector<Item> all;
    std::vector<Accent> accentList;
    std::vector<ShortcutGroup> keys;
};
} // namespace bb::model
