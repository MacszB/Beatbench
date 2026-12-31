#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <set>
#include <vector>

// Words of other languages for the AI voices, which were made for English: each letter gets the nearest sound they have,
// by the rules in data/voice/letters.txt. Other alphabets are turned into Latin letters by Windows first.
namespace bb::voice
{
struct Language { const char* id; const char* name; };
const std::vector<Language>& languages(); // "en" first

class OtherLanguages
{
public:
    void read (const juce::String& letters, const juce::String& kanji);
    static juce::String composed (const juce::String& s);   // a letter and its accent as one
    static bool isLetter (juce::juce_wchar c); // of any alphabet
    // which alphabet: "latin", "han", or the language ("ja", "ru", ...); "xx" for one without rules of its own
    static juce::String alphabet (juce::juce_wchar c);
    // the language of a text in Latin letters: "en" unless enough speaks for another
    juce::String guess (const juce::StringArray& words, const std::function<bool (const juce::String&)>& isEnglish) const;
    juce::String byLetters (const juce::String& word) const; // for one word with letters English doesn't have
    // how a word in small letters sounds. sure: false when the writing doesn't tell all of it (Arabic's vowels, a rare kanji)
    juce::String say (const juce::String& word, const juce::String& language, bool& sure) const;

private:
    struct Rule { juce::String before, letters, after, sounds; };
    struct Rules
    {
        juce::String stress, accents, tell;
        bool plain = false; // "ipa"
        std::vector<Rule> rules;
        std::map<juce::String, juce::String> words;
        std::set<juce::String> common;
    };
    juce::String letters (const juce::String& word, const Rules& r) const;
    std::map<juce::String, Rules> all;
    std::vector<std::pair<juce::String, juce::String>> kanji; // longest first
};
} // namespace bb::voice
