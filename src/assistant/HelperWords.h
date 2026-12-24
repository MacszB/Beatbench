#pragma once

#include "model/JsValue.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <vector>

// The built-in helper's ear: matching words, what people call the channels ("the hats", "it", "everything but
// the drums"), and what a command answers with. Shared by HelperCommands.cpp and HelperEdits.cpp.
namespace bb::assistant::words
{
using juce::String;

const std::wregex& compiled (const wchar_t* re); // (message thread only: it keeps them)
bool has (const String& t, const wchar_t* re);
juce::StringArray match (const String& t, const wchar_t* re); // the groups of the first match (0: all of it); empty when it doesn't match
String replaced (const String& t, const wchar_t* re, const wchar_t* with);

using Cats = juce::StringArray;
const Cats& drumCats();
inline constexpr auto drumsRe = L"\\b(drums?|drum ?kits?|drum ?beats?|drum ?patterns?|the beat|percussion section)\\b";
inline constexpr auto allRe = L"\\b(everything|every channel|every (sound|instrument|track)|all (of )?(the )?(channels?|tracks?|sounds?|instruments?|of (it|them))|all of (it|them)|the lot|(the )?whole thing except)\\b";
inline constexpr auto masterRe = L"\\b(master|the (whole |entire |full )?(song|mix|track|project)|overall|whole thing|main volume|total volume)\\b";
inline constexpr auto itRe = L"\\b(it|its|it's|that|this|them|those|these|same)\\b";
inline constexpr auto exceptRe = L"\\b(except(?: for)?|but not|apart from|other than|besides|aside from|excluding|minus)\\b";
inline constexpr auto upRe = L"\\b(more|up|increase|raise|boost|add|louder|extra|crank|higher|bigger|give|put|some|heavier|stronger|bump|pump up|push|lift|stronger|amp|beef|dial up|ramp up|slap|drench|soak)\\b";
inline constexpr auto downRe = L"\\b(less|down|decrease|reduce|lower|cut|quieter|softer|tame|smaller|lighter|weaker|drop|tone down|pull|back off|ease|dial back|tuck|dip|drier|not so|not as|too (much|loud|high|wet|strong|heavy))\\b";
inline constexpr auto offRe = L"\\b(no|remove|without|kill|get rid of|take (off|out|away)|turn off|off|zero|dry|none|delete|clear|stop|ditch|strip|lose)\\b";

String catOf (const juce::var& channel); // its sound's category
String plain (const String& s);          // lower case, letters and digits
String nameOf (const juce::var& channel);
String idOf (const juce::var& channel);

struct Targets
{
    std::vector<juce::var> list;
    bool master = false, all = false, drums = false;
    String missing; // a kind of sound that was named, but the project has none
    String but;     // "everything but the drums"
    bool any() const { return master || ! list.empty(); }
    String names() const;
};
Targets targetsIn (const String& text, const juce::var& S); // the channels a text names: by their own names first, else by the kind of sound
String besidesNames (const String& text, const juce::var& S); // what a text says besides naming channels
String soundFor (const String& what);                         // a sound of the library by a description ("a real piano"); empty: none like that
String soundNameOf (const String& soundId);

struct Reply
{
    juce::StringArray say;
    juce::Array<juce::var> acts;
    void act (std::initializer_list<std::pair<const char*, juce::var>> f);
};

struct Context
{
    const juce::var& S;
    std::vector<String> last;                 // the channels the last part was about ("it")
    std::vector<String> earlier {};           // and the last message
    std::map<String, double> now {};          // values already changed in this message: "chId.key"
    std::optional<Targets> instead {};        // the last command again, for these
    std::vector<String> group {};             // the channels it added one after the other: "them"
    double value (const juce::var& ch, const char* key, double dflt);
    // what a part is about: what it names, "it" (the last one, or the selected channel), else nothing
    Targets resolve (const String& t, bool orSelected);
    void about (const Targets& t);
};

double amountOf (const String& t);                    // .5 "a bit", 1, 2 "a lot"
std::optional<double> percentIn (const String& t);    // "40%", "half", "max"
String pct (double v);
std::optional<std::pair<String, String>> stepsIn (const String& t); // "on every beat", "on 2 and 4": 16 steps, and how to say it
} // namespace bb::assistant::words
