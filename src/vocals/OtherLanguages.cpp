#include "vocals/OtherLanguages.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <mutex>

namespace bb::voice
{
using juce::String;
using juce::juce_wchar;

namespace
{
String u8 (const char* s) { return String (juce::CharPointer_UTF8 (s)); }

// Windows' own ICU (since 2019), which knows how every alphabet is written in Latin letters
String latin (const String& s, bool chinese)
{
    using Open = void* (__cdecl*) (const wchar_t*, int, int, const wchar_t*, int, void*, int*);
    using Run = void (__cdecl*) (const void*, wchar_t*, int*, int, int, int*, int*);
    static const auto dll = []
    {
        for (auto* n : { L"icu.dll", L"icuin.dll" })
            if (auto* m = LoadLibraryExW (n, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
                return m;
        return HMODULE {};
    }();
    static const auto open = dll != nullptr ? reinterpret_cast<Open> (reinterpret_cast<void*> (GetProcAddress (dll, "utrans_openU"))) : nullptr;
    static const auto run = dll != nullptr ? reinterpret_cast<Run> (reinterpret_cast<void*> (GetProcAddress (dll, "utrans_transUChars"))) : nullptr;
    if (open == nullptr || run == nullptr)
        return {};
    // (Chinese: the tones aren't sung)
    static std::mutex lock;
    const std::scoped_lock g (lock);
    static void* made[2] {};
    auto*& t = made[chinese ? 1 : 0];
    int bad = 0;
    if (t == nullptr)
        t = open (chinese ? L"Any-Latin; NFD; [\u0300\u0301\u0304\u030c] Remove; NFC; Lower" : L"Any-Latin; NFC; Lower", -1, 0, nullptr, 0, nullptr, &bad);
    if (t == nullptr || bad > 0)
        return {};
    const auto* text = s.toWideCharPointer();
    std::vector<wchar_t> b (static_cast<size_t> (s.length()) * 8 + 64);
    const auto n = std::min (wcslen (text), b.size() - 1);
    std::copy_n (text, n, b.begin());
    int length = static_cast<int> (n), limit = length;
    run (t, b.data(), &length, static_cast<int> (b.size()) - 1, 0, &limit, &bad);
    return bad > 0 ? String() : String (b.data(), static_cast<size_t> (std::clamp (length, 0, static_cast<int> (b.size()) - 1)));
}

bool vowel (juce_wchar c)
{
    static const String all = u8 ("aeiouyáàâãäåāæéèêëēěęíìîïīıóòôõöøōőœúùûüūůűýÿăḗṓ");
    return all.containsChar (c);
}
bool consonant (juce_wchar c) { return c != 0 && c != '#' && ! vowel (c); }
bool sounded (juce_wchar c)
{
    static const String all = u8 ("AIOWYɑæɛəɪiɔuʊʌɜoɨae");
    return all.containsChar (c);
}

bool fits (const String& want, juce_wchar next, juce_wchar then)
{
    if (want.isEmpty())
        return true;
    if (want == "CC")
        return consonant (next) && consonant (then);
    for (auto c = want.getCharPointer(); ! c.isEmpty(); ++c)
        if (*c == 'V' ? vowel (next) : *c == 'C' ? consonant (next) : *c == next)
            return true;
    return false;
}
} // namespace

const std::vector<Language>& languages()
{
    static const std::vector<Language> l {
        { "en", "English" }, { "es", "Spanish" }, { "pt", "Portuguese" }, { "it", "Italian" }, { "fr", "French" }, { "de", "German" }, { "da", "Danish / Norwegian" }, { "sv", "Swedish" }, { "is", "Icelandic" },
        { "fi", "Finnish" }, { "pl", "Polish" }, { "cs", "Czech / Slovak / Croatian" }, { "hu", "Hungarian" }, { "ro", "Romanian" }, { "tr", "Turkish" }, { "ru", "Russian / Ukrainian" }, { "el", "Greek" },
        { "ja", "Japanese" }, { "ko", "Korean" }, { "zh", "Chinese" }, { "hi", "Hindi" }, { "xx", "Another language" } };
    return l;
}

void OtherLanguages::read (const String& text, const String& kanjiText)
{
    Rules* now = nullptr;
    for (const auto& l : juce::StringArray::fromLines (text))
    {
        if (l.isEmpty() || l.startsWith ("#"))
            continue;
        auto parts = juce::StringArray::fromTokens (l, " ", "");
        if (l.startsWith ("["))
        {
            now = &all[l.substring (1).upToFirstOccurrenceOf ("]", false, false)];
            now->stress = parts[1];
            now->accents = parts[2] == "-" ? String() : parts[2];
            now->plain = parts[3] == "ipa";
        }
        else if (now == nullptr)
            continue;
        else if (parts[0] == "=")
            for (int i = 1; i + 1 < parts.size(); i += 2)
                now->words[parts[i]] = parts[i + 1];
        else if (parts[0] == "?")
            now->common.insert (parts.begin() + 1, parts.end());
        else if (parts[0] == "!")
            now->tell = parts[1];
        else
            for (auto& p : parts)
            {
                if (p.isEmpty())
                    continue;
                Rule r;
                r.sounds = p.fromLastOccurrenceOf ("=", false, false);
                auto k = p.upToLastOccurrenceOf ("=", false, false);
                if (k.startsWith ("("))
                {
                    r.before = k.substring (1).upToFirstOccurrenceOf (")", false, false);
                    k = k.fromFirstOccurrenceOf (")", false, false);
                }
                if (k.endsWith (")"))
                {
                    r.after = k.fromFirstOccurrenceOf ("(", false, false).dropLastCharacters (1);
                    k = k.upToFirstOccurrenceOf ("(", false, false);
                }
                else if (k.endsWith ("#"))
                {
                    r.after = "#";
                    k = k.dropLastCharacters (1);
                }
                r.letters = k;
                now->rules.push_back (std::move (r));
            }
    }
    for (const auto& l : juce::StringArray::fromLines (kanjiText))
        if (! l.startsWith ("#"))
        {
            const auto p = juce::StringArray::fromTokens (l, " ", "");
            for (int i = 0; i + 1 < p.size(); i += 2)
                kanji.emplace_back (p[i], p[i + 1]);
        }
    std::stable_sort (kanji.begin(), kanji.end(), [] (auto& a, auto& b) { return a.first.length() > b.first.length(); });
}

String OtherLanguages::composed (const String& s)
{
    const auto* in = s.toWideCharPointer();
    const int n = NormalizeString (NormalizationC, in, -1, nullptr, 0);
    std::vector<wchar_t> b (static_cast<size_t> (std::max (1, n)) + 1);
    return n > 0 && NormalizeString (NormalizationC, in, -1, b.data(), n) > 0 ? String (b.data()) : s;
}

bool OtherLanguages::isLetter (juce_wchar c)
{
    const auto in = [c] (juce_wchar a, juce_wchar b) { return c >= a && c <= b; };
    if (c < 128)
        return in ('a', 'z') || in ('A', 'Z');
    return (in (0xc0, 0x24f) && c != 0xd7 && c != 0xf7) || (in (0x300, 0x1fff) && c != 0x37e && c != 0x387 && c != 0x589 && c != 0x60c && c != 0x61b && c != 0x61f && c != 0x6d4 && c != 0x964 && c != 0x965 && ! in (0x660, 0x669) && ! in (0x966, 0x96f))
        || in (0x3005, 0x3007) || in (0x3041, 0x30fa) || in (0x30fc, 0x312f) || in (0x3400, 0x9fff) || in (0xac00, 0xd7a3) || in (0xf900, 0xfaff) || in (0xff66, 0xff9d) || in (0x20000, 0x3ffff);
}

String OtherLanguages::alphabet (juce_wchar c)
{
    const auto in = [c] (juce_wchar a, juce_wchar b) { return c >= a && c <= b; };
    return c < 0x370 || in (0x1e00, 0x1eff) ? "latin" : in (0x370, 0x3ff) || in (0x1f00, 0x1fff) ? "el" : in (0x400, 0x52f) ? "ru" : in (0x900, 0x97f) ? "hi" : in (0x3041, 0x30ff) || in (0xff66, 0xff9d) ? "ja"
         : in (0xac00, 0xd7a3) || in (0x1100, 0x11ff) ? "ko" : in (0x3005, 0x3007) || in (0x3400, 0x9fff) || in (0xf900, 0xfaff) || in (0x20000, 0x3ffff) ? "han" : "xx";
}

String OtherLanguages::guess (const juce::StringArray& words, const std::function<bool (const String&)>& isEnglish) const
{
    const auto& english = all.at ("en").common;
    double own = 0;
    std::map<String, double> score;
    auto each = words;
    each.removeDuplicates (false);
    for (auto& w : each)
    {
        const bool plain = english.contains (w), listed = isEnglish (w);
        own += plain ? 1 : w.length() > 3 && listed ? .6 : 0;
        for (auto& [id, r] : all)
            if (id != "en")
                if (const bool has = ! listed && w.containsAnyOf (r.tell); r.common.contains (w) || has)
                    score[id] += has ? 1.5 : plain ? .5 : 1;
    }
    String best = "en";
    double top = own;
    for (auto& [id, s] : score)
        if (s > top && (s >= 2 || s * 2 >= each.size()))
        {
            best = id;
            top = s;
        }
    return best;
}

String OtherLanguages::byLetters (const String& w) const
{
    for (auto* id : { "es", "da", "de", "pl", "tr", "is", "cs", "hu", "ro", "fr", "pt" })
        if (const auto it = all.find (id); it != all.end() && w.containsAnyOf (it->second.tell))
            return id;
    return w.containsAnyOf (u8 ("áíóú")) ? "es" : "xx";
}

String OtherLanguages::letters (const String& w, const Rules& r) const
{
    if (const auto it = r.words.find (w); it != r.words.end())
        return it->second;
    std::vector<juce_wchar> x { '#' };
    for (auto c = w.getCharPointer(); ! c.isEmpty(); ++c)
        x.push_back (*c);
    x.insert (x.end(), 3, '#');
    struct Part { String sounds; bool accent; };
    std::vector<Part> parts;
    for (size_t i = 1; i + 3 < x.size();)
    {
        const auto found = std::find_if (r.rules.begin(), r.rules.end(), [&] (const Rule& q)
        {
            size_t k = i;
            for (auto c = q.letters.getCharPointer(); ! c.isEmpty(); ++c, ++k)
                if (k >= x.size() || x[k] != *c)
                    return false;
            return fits (q.before, x[i - 1], 0) && fits (q.after, k < x.size() ? x[k] : '#', k + 1 < x.size() ? x[k + 1] : '#');
        });
        if (found == r.rules.end())
        {
            ++i;
            continue;
        }
        parts.push_back ({ found->sounds, found->letters.containsAnyOf (r.accents) });
        i += static_cast<size_t> (found->letters.length());
    }
    // which syllables are stressed
    std::vector<size_t> v, at;
    for (size_t k = 0; k < parts.size(); ++k)
        for (auto c = parts[k].sounds.getCharPointer(); ! c.isEmpty(); ++c)
            if (sounded (*c))
            {
                v.push_back (k);
                break;
            }
    for (const auto k : v)
        if (parts[k].accent)
            at = { k };
    if (at.empty() && ! v.empty())
    {
        const auto next = v[v.size() > 1 ? v.size() - 2 : 0];
        if (r.stress == "each")
            at = v;
        else
            at = { r.stress == "last" ? v.back() : r.stress == "next" ? next : r.stress == "es" ? (String ("aeiouns").containsChar (w.getLastCharacter()) ? next : v.back()) : v.front() };
    }
    String out;
    for (size_t k = 0; k < parts.size(); ++k)
    {
        bool mark = std::find (at.begin(), at.end(), k) != at.end();
        for (auto c = parts[k].sounds.getCharPointer(); ! c.isEmpty(); ++c)
        {
            if (mark && sounded (*c))
            {
                out << String::charToString (0x2c8);
                mark = false;
            }
            out << String::charToString (*c);
        }
    }
    return out;
}

String OtherLanguages::say (const String& word, const String& language, bool& sure) const
{
    sure = language != "xx";
    const auto it = all.find (language);
    const auto& r = it != all.end() ? it->second : all.at ("xx");
    auto w = word;
    const auto script = alphabet (word[0]);
    if (script != "latin")
    {
        if (language == "ja")
        {
            for (auto& [k, kana] : kanji)
                w = w.replace (k, kana);
            // (the particles aren't said as they are written)
            if (w.length() > 1 && w.getLastCharacter() == 0x306f)
                w = w.dropLastCharacters (1) + String::charToString (0x308f);
            w = w.replaceCharacter (0x3092, 0x304a);
        }
        for (auto c = w.getCharPointer(); ! c.isEmpty(); ++c)
            if (language == "ja" ? alphabet (*c) == "han" : (*c >= 0x590 && *c <= 0x8ff) || (*c >= 0xe00 && *c <= 0xe7f)) // (what Windows can only half read)
                sure = false;
        w = latin (w, language == "zh");
        if (juce_wchar c = word[0]; c >= 0x590 && c <= 0x8ff) // (Arabic, Hebrew: no vowels are written)
        {
            String y;
            for (auto p = w.getCharPointer(); ! p.isEmpty(); ++p)
            {
                if (y.isNotEmpty() && isLetter (*p) && isLetter (y.getLastCharacter()) && consonant (*p) && consonant (y.getLastCharacter()) && ! (*p >= 0x300 && *p < 0x370))
                    y << "a";
                y << String::charToString (*p);
            }
            w = y;
        }
    }
    String out;
    String part;
    const auto flush = [&]
    {
        if (part.isNotEmpty())
            if (const auto s = letters (part, r); s.isNotEmpty())
                out << (out.isEmpty() ? "" : " ") << s;
        part.clear();
    };
    for (auto c = w.getCharPointer(); ! c.isEmpty(); ++c)
        if (isLetter (*c) || *c == '\'' || (*c >= 0x2b0 && *c < 0x2ff))
            part << String::charToString (*c);
        else
            flush();
    flush();
    if (r.plain)
        for (auto& [a, b] : { std::pair { "A", "e" }, { "O", "o" }, { "ɑ", "a" }, { "W", "aʊ" }, { "I", "aɪ" }, { "Y", "ɔɪ" }, { "ɹ", "r" }, { "ʧ", "tʃ" }, { "ʤ", "dʒ" } })
            out = out.replace (u8 (a), u8 (b));
    return out;
}
} // namespace bb::voice
