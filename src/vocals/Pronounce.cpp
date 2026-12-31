#include "vocals/Pronounce.h"

#include "platform/Resource.h"

#include <algorithm>
#include <map>
#include <optional>

namespace bb::voice
{
namespace
{
using S = std::string;
bool ends (const S& w, std::string_view e) { return w.size() > e.size() && std::string_view (w).substr (w.size() - e.size()) == e; }
S cut (const S& w, size_t n) { return w.substr (0, w.size() - n); }
bool endsIn (const S& p, std::initializer_list<const char*> sounds)
{
    return std::any_of (sounds.begin(), sounds.end(), [&p] (auto* x) { return p.size() >= std::strlen (x) && p.compare (p.size() - std::strlen (x), S::npos, x) == 0; });
}
bool hissing (const S& p) { return endsIn (p, { "s", "z", "ʃ", "ʒ", "ʧ", "ʤ" }); }
S plural (const S& p) { return p + (hissing (p) ? "ᵻz" : endsIn (p, { "p", "t", "k", "f", "θ" }) ? "s" : "z"); }
S past (const S& p) { return p + (endsIn (p, { "t", "d" }) ? "ᵻd" : endsIn (p, { "p", "k", "f", "θ", "s", "ʃ", "ʧ" }) ? "t" : "d"); }

// a word on its own: held a little longer
const std::map<S, S>& alone()
{
    static const std::map<S, S> m { { "ah", "ˈɑː" }, { "oh", "ˈO" }, { "ooh", "ˈuː" }, { "oo", "ˈuː" }, { "eh", "ˈA" }, { "la", "lˈɑː" }, { "na", "nˈɑː" }, { "a", "ˈA" }, { "the", "ðˈʌ" } };
    return m;
}
// "é" as "e"
S plainLetters (const juce::String& w)
{
    static const juce::String from (juce::CharPointer_UTF8 ("àáâãäåāăąçćčďđèéêëēěęğìíîïīıłńñňòóôõöøōőřśšşșťţțùúûüūůűýÿźżž")), to ("aaaaaaaaacccddeeeeeeegiiiiiilnnnoooooooorssssstttuuuuuuuyyzzz");
    static const std::pair<const char*, const char*> two[] { { "æ", "ae" }, { "œ", "oe" }, { "ß", "ss" }, { "þ", "th" }, { "ð", "d" } };
    auto x = w.replaceCharacters (from, to);
    for (auto& [a, b] : two)
        x = x.replace (juce::CharPointer_UTF8 (a), b);
    return x.toStdString();
}
} // namespace

void Pronounce::Table::read (S t)
{
    text = std::move (t);
    lines.clear();
    for (size_t i = 0; i < text.size();)
    {
        lines.push_back (i);
        const auto e = text.find ('\n', i);
        i = e == S::npos ? text.size() : e + 1;
    }
}

std::string_view Pronounce::Table::find (std::string_view key) const
{
    const auto at = [this] (size_t i) { const auto e = text.find ('\t', i); return std::string_view (text).substr (i, e - i); };
    const auto it = std::lower_bound (lines.begin(), lines.end(), key, [&at] (size_t i, std::string_view k) { return at (i) < k; });
    if (it == lines.end() || at (*it) != key)
        return {};
    const auto a = *it + key.size() + 1, e = text.find ('\n', a);
    return std::string_view (text).substr (a, (e == S::npos ? text.size() : e) - a);
}

const Pronounce& Pronounce::shared()
{
    static const Pronounce p;
    return p;
}

Pronounce::Pronounce()
{
    const auto pack = platform::embedded ("BB_SPEECH");
    if (pack.data == nullptr)
        return;
    juce::ZipFile zip (std::make_unique<juce::MemoryInputStream> (pack.data, pack.size, false));
    const auto file = [&zip] (const char* name)
    {
        const int i = zip.getIndexOfFileName (name);
        juce::MemoryBlock b;
        if (const std::unique_ptr<juce::InputStream> in (i >= 0 ? zip.createStreamForEntry (i) : nullptr); in != nullptr)
            in->readIntoMemoryBlock (b);
        return S (static_cast<const char*> (b.getData()), b.getSize());
    };
    words.read (file ("words.txt"));
    rules.read (file ("letters.txt"));
    numbers.read (file ("tokens.txt"));
    brands.read (file ("names.txt"));
    const auto text = [&file] (const char* name) { const auto s = file (name); return juce::String::fromUTF8 (s.data(), static_cast<int> (s.size())); };
    others.read (text ("other.txt"), text ("kanji.txt"));
}

juce::String Pronounce::number (juce::int64 n)
{
    static const char* const small[] { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen" };
    static const char* const tens[] { "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety" };
    const auto rest = [] (juce::int64 r) { return r > 0 ? " " + number (r) : juce::String(); };
    if (n < 20)
        return small[std::max<juce::int64> (0, n)];
    if (n < 100)
        return tens[n / 10] + rest (n % 10);
    if (n < 1000 && n % 100 > 0 && n % 100 < 10) // "eight oh eight"
        return juce::String (small[n / 100]) + " oh " + small[n % 10];
    if (n < 1000)
        return juce::String (small[n / 100]) + " hundred" + rest (n % 100);
    if ((n >= 1100 && n < 2000 && n % 100 >= 10) || (n >= 2010 && n < 2100)) // years
        return number (n / 100) + " " + number (n % 100);
    if (n < 1000000)
        return number (n / 1000) + " thousand" + rest (n % 1000);
    return number (n / 1000000) + " million" + rest (n % 1000000);
}

S Pronounce::spell (const S& w) const
{
    static const char* const names[] { "ˈA", "bˈi", "sˈi", "dˈi", "ˈi", "ˈɛf", "ʤˈi", "ˈAʧ", "ˈI", "ʤˈA", "kˈA", "ˈɛl", "ˈɛm", "ˈɛn", "ˈO", "pˈi", "kjˈu", "ˈɑɹ", "ˈɛs", "tˈi", "jˈu", "vˈi", "dˈʌbᵊlju", "ˈɛks", "wˈI", "zˈi" };
    S out;
    for (const char c : w)
        if (c >= 'a' && c <= 'z')
            out += (out.empty() ? "" : " ") + S (names[c - 'a']);
    return out;
}

S Pronounce::letters (const S& w) const
{
    static constexpr std::pair<size_t, size_t> windows[] { { 5, 5 }, { 4, 5 }, { 4, 4 }, { 3, 4 }, { 3, 3 }, { 2, 3 }, { 2, 2 }, { 1, 2 }, { 1, 1 }, { 0, 1 }, { 0, 0 } };
    const S x = "######" + w + "######";
    S out;
    for (size_t i = 6; i < 6 + w.size(); ++i)
        for (auto [l, r] : windows)
        {
            const auto key = x.substr (i - l, l) + "|" + x[i] + "|" + x.substr (i + 1, r);
            // (a letter that isn't heard has an empty entry, so ask for the line itself)
            const auto at = std::lower_bound (rules.lines.begin(), rules.lines.end(), key, [this] (size_t a, const S& k) { return std::string_view (rules.text).substr (a, rules.text.find ('\t', a) - a) < k; });
            if (at == rules.lines.end() || rules.text.compare (*at, key.size() + 1, key + "\t") != 0)
                continue;
            const auto a = *at + key.size() + 1;
            out += rules.text.substr (a, rules.text.find ('\n', a) - a);
            break;
        }
    return out;
}

S Pronounce::known (const S& w) const
{
    const auto in = [this] (const S& x) { return S (words.find (x)); };
    if (auto p = in (w); ! p.empty())
        return p;
    // "runnin'", "runnin"
    if (ends (w, "in'") || ends (w, "in"))
        if (auto p = known ((w.back() == '\'' ? cut (w, 1) : w) + "g"); endsIn (p, { "ŋ" }))
            return cut (p, std::strlen ("ŋ")) + "n";
    static const std::pair<const char*, const char*> tails[] { { "'ll", "ᵊl" }, { "'re", "əɹ" }, { "'ve", "əv" }, { "'d", "d" }, { "'m", "m" }, { "n't", "ᵊnt" } };
    for (auto& [t, p] : tails)
        if (ends (w, t))
            if (const auto b = known (cut (w, std::strlen (t))); ! b.empty())
                return b + p;
    if (ends (w, "'s") || ends (w, "s'"))
        if (const auto b = known (cut (w, 2)); ! b.empty())
            return plural (b);
    if (w.find ('\'') != S::npos)
    {
        S x;
        std::copy_if (w.begin(), w.end(), std::back_inserter (x), [] (char c) { return c != '\''; });
        return x.empty() ? S() : known (x);
    }
    // endings on a word that is in the list
    const auto base = [&in] (const S& x) // "danc", "dripp"
    {
        auto p = in (x);
        if (p.empty())
            p = in (x + "e");
        if (p.empty() && x.size() > 3 && x[x.size() - 1] == x[x.size() - 2])
            p = in (cut (x, 1));
        return p;
    };
    if (w.size() > 3 && ends (w, "s") && ! ends (w, "ss"))
    {
        auto b = in (cut (w, 1));
        if (b.empty() && ends (w, "ies"))
            b = in (cut (w, 3) + "y");
        if (b.empty() && ends (w, "es"))
            b = in (cut (w, 2));
        if (! b.empty())
            return plural (b);
    }
    if (w.size() > 4 && ends (w, "ed"))
        if (const auto b = base (cut (w, 2)); ! b.empty())
            return past (b);
    if (w.size() > 5 && ends (w, "ing"))
        if (const auto b = base (cut (w, 3)); ! b.empty())
            return b + "ɪŋ";
    // "yeahhh", "nooooo"
    for (const size_t keep : { size_t (2), size_t (1) })
    {
        S x;
        for (size_t i = 0, run = 0; i < w.size(); ++i)
        {
            run = i > 0 && w[i] == w[i - 1] ? run + 1 : 1;
            size_t n = run;
            for (size_t j = i + 1; j < w.size() && w[j] == w[i]; ++j)
                ++n;
            if (n < 3 || run <= keep)
                x += w[i];
        }
        if (x != w)
            if (auto p = known (x); ! p.empty())
                return p;
    }
    return {};
}

S Pronounce::word (const S& w, bool capitals, juce::StringArray& guessed) const
{
    if (auto p = known (w); ! p.empty())
        return p;
    S x;
    std::copy_if (w.begin(), w.end(), std::back_inserter (x), [] (char c) { return c != '\''; });
    if (x.empty())
        return {};
    if (x.size() == 1 || (capitals && x.size() <= 4) || (x.size() <= 3 && x.find_first_of ("aeiouy") == S::npos))
        return spell (x);
    // two words in one: "beatbench", "lowkey"
    S best;
    size_t even = 0;
    for (size_t i = 3; i + 3 <= x.size(); ++i)
        if (const auto a = words.find (x.substr (0, i)), b = words.find (x.substr (i)); ! a.empty() && ! b.empty() && std::min (i, x.size() - i) > even)
        {
            even = std::min (i, x.size() - i);
            S second (b);
            for (size_t m; (m = second.find ("ˈ")) != S::npos;)
                second.replace (m, std::strlen ("ˈ"), "ˌ");
            best = S (a) + second;
        }
    guessed.addIfNotAlreadyThere (juce::String (x));
    return best.empty() ? letters (x) : best;
}

Said Pronounce::say (const juce::String& written, const juce::String& language) const
{
    using juce::String;
    // the text as words and pauses
    struct Piece { String word, pause; bool capitals = false; };
    std::vector<Piece> pieces;
    auto text = written.replace ("&", " and ").replace ("@", " at ").replace ("%", " percent ").replace ("+", " plus ").replace ("...", juce::CharPointer_UTF8 ("…"));
    for (const auto c : { 0x2019, 0x2018, 0x2bc, 0xb4 })
        text = text.replaceCharacter (static_cast<juce::juce_wchar> (c), '\'');
    // (a letter and its accent as one)
    if (juce::CharPointer_UTF8 marks ("\xcc\x80\xcc\x81\xcc\x82\xcc\x83\xcc\x88\xcc\x8a\xcc\xa7"); text.containsAnyOf (String (marks)))
        text = OtherLanguages::composed (text);
    String w, digits;
    const auto flush = [&]
    {
        if (digits.isNotEmpty())
        {
            // (long ones and "007" digit by digit)
            if (digits.length() > 9 || (digits.length() > 1 && digits[0] == '0'))
                for (int i = 0; i < digits.length(); ++i)
                    pieces.push_back ({ number (digits.substring (i, i + 1).getIntValue()), {}, false });
            else
                for (auto& n : juce::StringArray::fromTokens (number (digits.getLargeIntValue()), " ", {}))
                    pieces.push_back ({ n, {}, false });
            digits.clear();
        }
        const auto word1 = w.trimCharactersAtStart ("'");
        if (word1.isNotEmpty())
            pieces.push_back ({ word1.toLowerCase(), {}, word1.length() > 1 && word1 == word1.toUpperCase() && word1 != word1.toLowerCase() });
        w.clear();
    };
    const bool shouting = text == text.toUpperCase(); // (all in capitals: words all the same)
    static const String pauses (juce::CharPointer_UTF8 (".,!?;:—…")), theirs (juce::CharPointer_UTF8 ("。、！？，；：।؟،؛۔")), same (juce::CharPointer_UTF8 (".,!?,;:.?,;."));
    const auto ascii = [] (juce::juce_wchar c) { return c < 128 && juce::CharacterFunctions::isLetterOrDigit (c); };
    for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c)
    {
        auto ch = *c;
        if (const int i = theirs.indexOfChar (ch); i >= 0)
            ch = same[i];
        // "mp3", "deadmau5": letters and digits together that are in the list
        if (w.isEmpty() && digits.isEmpty() && ascii (ch))
        {
            String both;
            auto e = c;
            for (; ascii (*e); ++e)
                both << String::charToString (*e);
            if (both.containsAnyOf ("0123456789") && both.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") && words.has (both.toLowerCase().toStdString()))
            {
                pieces.push_back ({ both.toLowerCase(), {}, false });
                for (int i = 1; i < both.length(); ++i)
                    ++c;
                continue;
            }
        }
        if (OtherLanguages::isLetter (ch) || ch == '\'')
        {
            if (digits.isNotEmpty() || (w.isNotEmpty() && ch != '\'' && (OtherLanguages::alphabet (ch) == "latin") != (OtherLanguages::alphabet (w.getLastCharacter()) == "latin") && w.getLastCharacter() != '\''))
                flush();
            w << String::charToString (ch);
        }
        else if (ch >= '0' && ch <= '9')
        {
            if (w.isNotEmpty())
                flush();
            digits << String::charToString (ch);
        }
        else if (ch == ',' && digits.isNotEmpty() && juce::CharacterFunctions::isDigit (c[1]))
            continue; // "1,000"
        else
        {
            flush();
            if (pauses.containsChar (ch) && ! pieces.empty() && pieces.back().pause.isEmpty())
                pieces.push_back ({ {}, String::charToString (ch), false });
        }
    }
    flush();
    Said out;
    const auto count = std::count_if (pieces.begin(), pieces.end(), [] (auto& p) { return p.word.isNotEmpty(); });
    if (count == 0 || ! ready())
        return out;
    // which language it is in
    juce::StringArray latin;
    bool kana = false;
    for (auto& p : pieces)
        if (p.word.isNotEmpty())
        {
            if (OtherLanguages::alphabet (p.word[0]) == "latin")
                latin.add (p.word);
            for (auto c = p.word.getCharPointer(); ! c.isEmpty(); ++c)
                kana = kana || OtherLanguages::alphabet (*c) == "ja";
        }
    const auto spoken = latin.isEmpty() ? String() : language.isNotEmpty() ? language : others.guess (latin, [this] (const String& x) { return ! known (x.toStdString()).empty(); });
    out.language = spoken;
    // a word in no English list, or in another language
    const auto other = [&] (const Piece& p) -> std::optional<S>
    {
        const auto script = OtherLanguages::alphabet (p.word[0]);
        const auto own = p.word.toStdString();
        String l;
        if (script != "latin")
            l = script == "han" ? (kana || language == "ja" ? "ja" : "zh") : script;
        else if (const S brand (brands.find (own)); ! brand.empty())
            return brand;
        else if (spoken != "en")
            l = spoken;
        else if (p.word.toStdString() == plainLetters (p.word) || words.has (own))
            return std::nullopt;
        else
        {
            const auto plain = plainLetters (p.word);
            if (const auto k = known (plain); ! k.empty())
                return k;
            l = others.byLetters (p.word); // (a foreign word in an English line)
            if (l == "xx" && std::all_of (plain.begin(), plain.end(), [] (char c) { return c > 0; }))
                return word (plain, false, out.guessed);
        }
        bool sure = true;
        const auto s = others.say (p.word, l, sure);
        if (! sure || (script == "latin" && spoken == "en"))
            out.guessed.addIfNotAlreadyThere (p.word);
        if (script != "latin" && out.language.isEmpty())
            out.language = l;
        return s.toStdString();
    };
    S all;
    S next; // (from the last word to the first: "the" and "to" sound different before a vowel)
    for (size_t i = pieces.size(); i-- > 0;)
    {
        auto& p = pieces[i];
        if (p.word.isEmpty())
        {
            all = p.pause.toStdString() + (all.empty() ? "" : " ") + all;
            next.clear();
            continue;
        }
        S s;
        const bool vowel = ! next.empty() && [&next]
        {
            const juce::String n (juce::CharPointer_UTF8 (next.c_str()));
            static const juce::String vowels (juce::CharPointer_UTF8 ("əɪiɛæɑʌOIAɔuɜʊYWᵊᵻɐ"));
            for (auto c = n.getCharPointer(); ! c.isEmpty(); ++c)
                if (*c != 0x2c8 && *c != 0x2cc)
                    return vowels.containsChar (*c);
            return false;
        }();
        if (const auto o = other (p); o)
            s = *o;
        else if (const auto it = alone().find (p.word.toStdString()); count == 1 && it != alone().end())
            s = it->second;
        else if (p.word == "the")
            s = vowel ? "ði" : "ðə";
        else if (p.word == "a" && ! next.empty())
            s = "ɐ";
        else if (p.word == "to" && ! next.empty())
            s = vowel ? "tʊ" : "tə";
        else
            s = word (p.word.toStdString(), p.capitals && ! shouting, out.guessed);
        if (s.empty())
            continue;
        const bool pauseNext = ! all.empty() && pauses.containsChar (juce::String (juce::CharPointer_UTF8 (all.c_str()))[0]);
        all = s + (all.empty() || pauseNext ? "" : " ") + all;
        next = s;
    }
    std::reverse (out.guessed.begin(), out.guessed.end());
    out.sounds = juce::String (juce::CharPointer_UTF8 (all.c_str()));
    if (out.sounds.isNotEmpty() && ! pauses.containsChar (out.sounds.getLastCharacter()))
        out.sounds << ".";
    return out;
}

std::vector<int64_t> Pronounce::tokens (const juce::String& sounds) const
{
    std::vector<int64_t> out;
    for (auto c = sounds.getCharPointer(); ! c.isEmpty(); ++c)
        if (const auto n = numbers.find (juce::String::charToString (*c).toStdString()); ! n.empty())
            out.push_back (std::stoll (S (n)));
    return out;
}
} // namespace bb::voice
