#pragma once

#include "vocals/OtherLanguages.h"

#include <juce_core/juce_core.h>

#include <string>
#include <string_view>
#include <vector>

// How words are said, for AI vocals: text to the voice model's sounds. About 240,000 English words, names, brands and slang
// come from a list; for the rest the letters around each letter tell what it usually sounds like (tools/make-speech.py makes
// both). Other languages: OtherLanguages.
namespace bb::voice
{
struct Said
{
    juce::String sounds;       // empty: nothing in the text can be said
    juce::StringArray guessed; // words in no list
    juce::String language;     // what it was read as: "en"
};

class Pronounce
{
public:
    static const Pronounce& shared(); // read the first time (a moment: not on the message thread)
    // language: one of languages(), or empty to find out
    Said say (const juce::String& text, const juce::String& language = {}) const;
    std::vector<int64_t> tokens (const juce::String& sounds) const;
    bool ready() const { return ! words.lines.empty(); }

    static juce::String number (juce::int64 n); // "eight hundred eight"

private:
    struct Table
    {
        std::string text;
        std::vector<size_t> lines; // where each starts, sorted by key
        void read (std::string t);
        std::string_view find (std::string_view key) const;
        bool has (std::string_view key) const { return ! find (key).empty(); }
    };
    Pronounce();
    std::string word (const std::string& w, bool capitals, juce::StringArray& guessed) const;
    std::string known (const std::string& w) const;  // in the list, or made from a word that is ("drippin'", "ghosts")
    std::string spell (const std::string& w) const;  // letter by letter: "d j"
    std::string letters (const std::string& w) const;
    Table words, rules, numbers, brands; // (brands: what sounds the same in every language)
    OtherLanguages others;
};
} // namespace bb::voice
