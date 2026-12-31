#pragma once

#include <juce_core/juce_core.h>

#include <string>
#include <string_view>
#include <vector>

// How English is said, for AI vocals: text to the voice model's sounds. About 180,000 words come from a list; for the rest
// (names, slang) the letters around each letter tell what it usually sounds like (tools/make-speech.py makes both).
namespace bb::voice
{
struct Said
{
    juce::String sounds;       // empty: nothing in the text can be said
    juce::StringArray guessed; // words in no list
};

class Pronounce
{
public:
    static const Pronounce& shared(); // read the first time (a moment: not on the message thread)
    Said say (const juce::String& text) const;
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
    Table words, rules, numbers;
};
} // namespace bb::voice
