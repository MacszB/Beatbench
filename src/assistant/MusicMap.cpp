#include "assistant/MusicMap.h"

#include <BinaryData.h>

#include <algorithm>
#include <map>
#include <regex>
#include <unordered_map>
#include <unordered_set>

namespace bb::assistant
{
using juce::String;
using juce::StringArray;

namespace
{
juce::juce_wchar plainLetter (juce::juce_wchar c)
{
    static const String from = String::fromUTF8 ("àáâãäåāăąçćčďđèéêëēęěğìíîïīıłñńňòóôõöøōőŕřśşšșťțùúûüūůűýÿžźżð"),
                        to = "aaaaaaaaacccddeeeeeeegiiiiiilnnnoooooooorrssssttuuuuuuuyyzzzd";
    c = juce::CharacterFunctions::toLowerCase (c);
    if (c < 128)
        return c;
    const int i = from.indexOfChar (c);
    return i >= 0 ? to[i] : c;
}
bool isWordChar (juce::juce_wchar c) { return juce::CharacterFunctions::isLetterOrDigit (c) || c == '$' || c == '&' || c == '+' || c == '!' || c == '_'; }

// a text's words, as names are compared: no accents, no apostrophes or dots inside
struct Word
{
    String text, stem; // "kaytranadas", "kaytranada" (from "Kaytranada's")
    int start = 0, end = 0;
};
std::vector<Word> wordsOf (const String& text)
{
    std::vector<Word> v;
    Word w;
    bool in = false;
    int i = 0;
    const auto close = [&]
    {
        if (in && w.text.isNotEmpty())
        {
            if (w.stem.isEmpty())
                w.stem = w.text;
            v.push_back (w);
        }
        w = {};
        in = false;
    };
    for (auto p = text.getCharPointer(); ! p.isEmpty(); ++p, ++i)
    {
        const auto c = *p;
        const bool quote = c == '\'' || c == 0x2019;
        if (isWordChar (c) && ! (c == '!' && ! juce::CharacterFunctions::isLetter (p[1])))
        {
            if (! in)
            {
                in = true;
                w.start = i;
            }
            w.text << String::charToString (plainLetter (c)) << (c == 0xe6 || c == 0xc6 ? "" : "");
            w.end = i + 1;
        }
        else if (in && quote)
        {
            if ((p[1] == 's' || p[1] == 'S') && ! isWordChar (p[2]))
                w.stem = w.text;
        }
        else if (in && c == '.' && isWordChar (p[1]))
            continue;
        else
            close();
    }
    close();
    return v;
}
String keyOf (const String& name)
{
    StringArray a;
    for (auto& w : wordsOf (name))
        a.add (w.text);
    return a.joinIntoString (" ");
}

struct Entry
{
    String name, style, tweaks, about, kind;
    double lo = 0, hi = 0;
    bool artist = false, common = false;
};
struct Map
{
    std::vector<Style> styles;
    std::map<String, size_t> styleAt;
    std::vector<Entry> entries;
    std::unordered_map<std::string, size_t> genres, artists;
    std::unordered_set<std::string> weak; // other names that are ordinary words
    size_t longest = 1;
    MusicCount count;
};
std::pair<double, double> range (const String& t)
{
    const double lo = t.upToFirstOccurrenceOf ("-", false, false).getDoubleValue(), hi = t.contains ("-") ? t.fromFirstOccurrenceOf ("-", false, false).getDoubleValue() : lo;
    return { lo, hi };
}
const Map& theMap()
{
    static const Map all = [] // (message thread first; read only afterwards)
    {
        Map m;
        const auto entries = [] (const String& text, const auto& each)
        {
            for (auto& e : StringArray::fromTokens (text, "|", ""))
                if (e.trim().isNotEmpty())
                    each (e.trim().upToFirstOccurrenceOf (" ", false, false), e.trim().fromFirstOccurrenceOf (" ", false, false).trim());
        };
        std::unordered_map<std::string, String> genreStyleOf, genreName;
        std::unordered_set<std::string> ordinary;
        for (auto& line : StringArray::fromLines (String::fromUTF8 (BinaryData::music_txt, BinaryData::music_txtSize)))
        {
            const auto f = StringArray::fromTokens (line, "\t", "");
            if (f[0] == "W") // genre names that are ordinary words
            {
                for (auto& n : StringArray::fromTokens (f[1], ",", ""))
                    ordinary.insert (keyOf (n).toStdString());
            }
            else if (f[0] == "S")
            {
                Style s;
                s.id = f[1];
                s.name = f[2];
                s.genre = f[3];
                s.kind = f[2];
                std::tie (s.lo, s.hi) = range (f[4]);
                s.swing = f[5].getDoubleValue();
                s.scale = f[6];
                for (auto& g : StringArray::fromTokens (f[7], ";", ""))
                {
                    Style::Parts p;
                    entries (g, [&p] (const String& role, const String& steps) { p.emplace_back (role, steps); });
                    s.grooves.push_back (p);
                }
                entries (f[8], [&s] (const String& role, const String& ids)
                {
                    auto list = StringArray::fromTokens (ids, ",", "");
                    list.trim();
                    s.sounds.emplace_back (role, list);
                });
                for (auto& c : StringArray::fromTokens (f[9], ";", ""))
                {
                    std::vector<int> d;
                    for (auto& n : StringArray::fromTokens (c.trim(), " ", ""))
                        d.push_back (n.getIntValue());
                    s.chords.push_back (d);
                }
                s.feel = f[10];
                s.mix = f[11];
                s.why = f[12];
                if (const auto* g = genreStyle (s.genre)) // (what it leaves out)
                    for (auto& [role, ids] : g->sounds)
                        if (s.soundsFor (role).isEmpty())
                            s.sounds.emplace_back (role, ids);
                m.styleAt[s.id] = m.styles.size();
                m.styles.push_back (std::move (s));
                ++m.count.styles;
            }
            else if (f[0] == "G" || f[0] == "A")
            {
                Entry e;
                e.artist = f[0] == "A";
                e.name = f[1];
                e.style = f[3];
                std::tie (e.lo, e.hi) = range (f[4]);
                e.tweaks = f[5];
                if (e.artist)
                {
                    // (a genre's name, or a style's id)
                    const auto k = keyOf (e.style).toStdString();
                    if (const auto it = genreStyleOf.find (k); it != genreStyleOf.end())
                    {
                        const auto& g = m.entries[m.genres[k]];
                        e.kind = genreName[k];
                        if (e.lo <= 0)
                            std::tie (e.lo, e.hi) = std::pair { g.lo, g.hi };
                        e.tweaks = (g.tweaks + " " + e.tweaks).trim(); // (its own come last, and win)
                        e.style = it->second;
                    }
                    ++m.count.artists;
                }
                else
                {
                    e.about = f[6];
                    genreStyleOf[keyOf (e.name).toStdString()] = e.style;
                    genreName[keyOf (e.name).toStdString()] = e.name;
                    ++m.count.genres;
                }
                if (m.styleAt.find (e.style) == m.styleAt.end())
                    continue;
                auto names = StringArray::fromTokens (f[2], ",", "");
                names.insert (0, e.name);
                auto& index = e.artist ? m.artists : m.genres;
                e.common = f[e.artist ? 6 : 7] == "common";
                for (auto& n : names)
                    if (const auto k = keyOf (n); k.length() > 1)
                    {
                        m.longest = std::max (m.longest, static_cast<size_t> (StringArray::fromTokens (k, " ", "").size()));
                        index.emplace (k.toStdString(), m.entries.size()); // (the first one keeps it)
                    }
                for (auto& n : StringArray::fromTokens (f[e.artist ? 7 : 8], ",", ""))
                    if (const auto k = keyOf (n); k.length() > 1)
                    {
                        index.emplace (k.toStdString(), m.entries.size());
                        m.weak.insert (k.toStdString());
                    }
                m.entries.push_back (std::move (e));
            }
        }
        // the base styles go by their names too
        for (auto& s : m.styles)
            for (auto& n : { s.name, s.id })
                if (m.genres.emplace (keyOf (n).toStdString(), m.entries.size()).second)
                {
                    m.longest = std::max (m.longest, static_cast<size_t> (StringArray::fromTokens (keyOf (n), " ", "").size()));
                    m.entries.push_back ({ s.name, s.id, {}, s.why, s.name, s.lo, s.hi, false, ordinary.count (keyOf (n).toStdString()) > 0 });
                }
        return m;
    }();
    return all;
}

void setMix (Style& s, const String& role, const String& what, double value, bool atLeast = false)
{
    auto parts = StringArray::fromTokens (s.mix, "|", "");
    parts.trim();
    parts.removeEmptyStrings();
    bool found = false;
    for (auto& p : parts)
    {
        auto w = StringArray::fromTokens (p, " ", "");
        if (w[0] != role)
            continue;
        found = true;
        bool set = false;
        for (int i = 1; i + 1 < w.size(); i += 2)
            if (w[i] == what)
            {
                w.set (i + 1, String (atLeast ? std::max (value, w[i + 1].getDoubleValue()) : value));
                set = true;
            }
        if (! set)
        {
            w.add (what);
            w.add (String (value));
        }
        p = w.joinIntoString (" ");
        break;
    }
    if (! found)
        parts.add (role + " " + what + " " + String (value));
    s.mix = parts.joinIntoString (" | ");
}
void tweak (Style& s, const String& tweaks)
{
    const std::wstring all (tweaks.toWideCharPointer());
    static const std::wregex one (L"scale:(?:harmonic minor|major pentatonic|minor pentatonic|\\S+)|\\S+");
    const auto feel = [&s] (const char* add, const char* drop)
    {
        auto w = StringArray::fromTokens (s.feel, " ", "");
        w.removeString (drop);
        w.addIfNotAlreadyThere (add);
        s.feel = w.joinIntoString (" ").trim();
    };
    for (std::wsregex_iterator it (all.begin(), all.end(), one), end; it != end; ++it)
    {
        const String t (it->str().c_str()), k = t.upToFirstOccurrenceOf (":", false, false), v = t.fromFirstOccurrenceOf (":", false, false);
        const double middle = (s.lo + s.hi) / 2;
        if (k == "scale")
            s.scale = v;
        else if (v.isNotEmpty())
        {
            bool set = false;
            for (auto& [role, ids] : s.sounds)
                if (role == k)
                {
                    ids = StringArray (v);
                    set = true;
                }
            if (! set)
                s.sounds.emplace_back (k, StringArray (v));
        }
        else if (t == "dark" || t == "bright")
            for (auto* r : { "chords", "lead" })
                setMix (s, r, "tone", t == "dark" ? .36 : .62);
        else if (t == "sad" && s.scale.contains ("major"))
            s.scale = "minor";
        else if (t == "happy" && ! s.scale.contains ("major"))
            s.scale = "major";
        else if (t == "distorted" || t == "hard")
            setMix (s, "bass", "drive", t == "hard" ? .25 : .5, true);
        else if (t == "soft")
            setMix (s, "lead", "tone", .42);
        else if (t == "lofi")
        {
            setMix (s, "chords", "tone", .36);
            setMix (s, "lead", "tone", .42);
            setMix (s, "chords", "drive", .12, true);
        }
        else if (t == "clean")
            setMix (s, "bass", "drive", 0);
        else if (t == "wet" || t == "dry")
            for (auto* r : { "chords", "lead" })
                setMix (s, r, "reverb", t == "wet" ? .5 : .04);
        else if (t == "sparse")
            feel ("sparse", "busy");
        else if (t == "busy")
            feel ("busy", "sparse");
        else if (t == "slow")
            s.hi = middle;
        else if (t == "fast")
            s.lo = middle;
    }
}
MusicName made (size_t at)
{
    const auto& m = theMap();
    const auto& e = m.entries[at];
    MusicName n;
    n.name = e.name;
    n.about = e.about;
    n.artist = e.artist;
    n.common = e.common;
    n.style = m.styles[m.styleAt.at (e.style)];
    if (e.lo > 0)
    {
        n.style.lo = e.lo;
        n.style.hi = e.hi;
    }
    tweak (n.style, e.tweaks);
    n.kind = ! e.artist ? e.name : e.kind.isNotEmpty() ? e.kind : n.style.name;
    n.style.id = keyOf (e.name);
    n.style.name = e.name;
    n.style.kind = n.kind;
    if (! e.artist && e.about.isNotEmpty())
        n.style.why = e.about + (e.about == n.style.why ? String() : ": " + n.style.why);
    return n;
}

const std::wregex& rx (const wchar_t* re) // (kept: the same few, over and over)
{
    static std::map<const wchar_t*, std::wregex> cache;
    auto it = cache.find (re);
    if (it == cache.end())
        it = cache.emplace (re, std::wregex (re, std::regex::ECMAScript | std::regex::icase)).first;
    return it->second;
}
bool matches (const String& t, const wchar_t* re) { return std::regex_search (std::wstring (t.toWideCharPointer()), rx (re)); }

// what comes before and after a name when it says what the music should be like
constexpr auto likeBefore = L"\\b(?:like|alike|similar to|inspired by|influenced by|(?:style|vibe|feel|sound|spirit|vein)s? (?:of|from|as|like)|by|ala|a la|reminds me of|fan of|recreate|copy|somewhere between|mix of|blend of|cross between) (?:some(?:thing)? |the |an? |old |early |classic |new |from |by |that |artist |band |producer |rapper |singer )*$";
constexpr auto typeAfter = L"^(?:'s|s')?[- ]*(?:type|typa|style|styled|inspired|ish|influenced)\\b";
constexpr auto musicAfter = L"^(?:'s|s')?[- ]*(?:(?:kinda |kind of |type |style )?(?:beats?|instrumentals?|music|songs?|tracks?|tunes?|loops?|vibes?|grooves?|rhythms?|drums?|drum ?(?:pattern|loop|beat|kit)s?|patterns?|bass ?lines?|bass|808s?|chords?|progressions?|melod(?:y|ies)|sounds?|synths?|leads?|kit|remix|production))\\b";
constexpr auto asks = L"^(?:so |ok(?:ay)?,? |hey,? |yo,? |and )*(?:how|what|whats|what's|who|whos|who's|why|where|when|which|explain|describe|define|tell me|teach me|do you know|you know|have you heard|ever heard|show me)\\b";
constexpr auto makes = L"\\b(?:make|making|create|write|give|gimme|build|cook(?: up)?|produce|do|start|generate|compose|drop|throw|want|need|wanna|try|play|let'?s|lets|come up with|whip up|hear|have|turn|change|switch|convert|flip|into)\\b";
constexpr auto articleBefore = L"(?:^|\\b(?:an?|some|any|another|more|real|proper|classic|typical|this|that|into|as|to|old|new|modern|dark|sad|hard|chill|fast|slow|happy|cool|crazy|nice|good|simple|\\d+ ?bpm|\\d+ ?bars? of|bars? of)) $";
} // namespace

std::optional<MusicName> musicNamed (const String& text)
{
    const auto& m = theMap();
    const auto words = wordsOf (text);
    const bool question = matches (text, asks), wants = matches (text, makes);
    std::optional<size_t> best;
    int bestScore = 0, start = 0, end = 0;
    for (size_t i = 0; i < words.size(); ++i)
    {
        String so;
        for (size_t n = 1; n <= m.longest && i + n <= words.size(); ++n)
        {
            const auto& w = words[i + n - 1];
            StringArray forms { (so + w.text).trim() };
            forms.addIfNotAlreadyThere ((so + w.stem).trim());
            if (w.text.length() > 4 && w.text.endsWithChar ('s'))
                forms.addIfNotAlreadyThere ((so + w.text.dropLastCharacters (1)).trim());
            so << w.text << " ";
            for (auto& f : forms)
                for (bool artist : { true, false })
                {
                    const auto& index = artist ? m.artists : m.genres;
                    const auto it = index.find (f.toStdString());
                    if (it == index.end())
                        continue;
                    const auto& e = m.entries[it->second];
                    const int from = words[i].start;
                    int to = w.end;
                    // (the full stop of "R.E.M." and "Jr." in the middle of a sentence is part of the name)
                    if (e.artist && ! e.name.isEmpty() && ! juce::CharacterFunctions::isLetterOrDigit (e.name.getLastCharacter()))
                        while (to < text.length() - 1 && String (juce::CharPointer_UTF8 (".!?>)'\"\xe2\x80\x99")).containsChar (text[to]))
                            ++to;
                    const auto before = text.substring (0, from), after = text.substring (to);
                    const bool alone = i == 0 && n == words.size(), type = matches (after, typeAfter), music = matches (after, musicAfter), liked = matches (before, likeBefore);
                    // a word that means something else as well, or a very short one
                    const bool weak = (e.common && f == keyOf (e.name)) || m.weak.count (f.toStdString()) > 0 || (n == 1 && f.length() < 4);
                    bool ok;
                    if (e.artist)
                        ok = type || (liked && (! weak || matches (after, L"^\\W*(?:$|does|do|did|would|makes?|but|and|with|please|at|in|or)"))) || (! weak && (alone || question || (music && (wants || after.length() < 30))));
                    else
                        ok = weak ? (type || music) && matches (before, articleBefore) && (wants || words.size() <= 4)
                                  : type || liked || music || alone || question || (wants && matches (before, articleBefore) && matches (after, L"^\\W*(?:$|at \\d|in |with |please|but|and)"));
                    if (! ok)
                        continue;
                    // the longest name; as an artist where the words say so
                    const int score = (to - from) * 4 + (type || liked ? 6 : 0) + (artist ? 1 : 0) + (weak ? -3 : 0);
                    if (score > bestScore)
                    {
                        bestScore = score;
                        best = it->second;
                        start = from;
                        end = to;
                    }
                }
        }
    }
    if (best)
    {
        auto r = made (*best);
        r.start = start;
        r.length = end - start;
        return r;
    }
    // a name in its place that is spelled a little differently: "a netspend type beat"
    static const std::wregex place (L"\\b(?:an?|some|make|like|by|style of) ((?:[^\\s,.!?]+ ){0,3}[^\\s,.!?]+?)(?:'s|s')?[- ](?:type|style) ?(?:beat|song|track|instrumental|thing|vibe)?|\\b(?:beat|song|track|something|instrumental)s? (?:like|by|in the style of|inspired by) ((?:[^\\s,.!?]+ ){0,3}[^\\s,.!?]+)$", std::regex::icase);
    const std::wstring w (text.toWideCharPointer());
    std::wsmatch f;
    if (! std::regex_search (w, f, place))
        return std::nullopt;
    const size_t g = f[1].matched ? 1 : 2;
    int at = static_cast<int> (f.position (g));
    String said (f.str (g).c_str());
    for (;;) // ("a hard netspend": from the right)
    {
        const auto k = keyOf (said);
        const int most = k.length() >= 9 ? 2 : k.length() >= 6 ? 1 : 0;
        if (most > 0 && ! matches (k, L"^(?:an?|the|make|me) "))
        {
            std::optional<size_t> near;
            int nearest = most + 1;
            for (auto& [name, e] : m.artists)
            {
                const auto l = static_cast<int> (name.size());
                if (std::abs (l - k.length()) > most || l < 6 || name[0] != k.toStdString()[0])
                    continue;
                // edits between the two, a swap of neighbours counting as one
                const auto a = k.toStdString();
                std::vector<std::vector<int>> d (a.size() + 1, std::vector<int> (name.size() + 1));
                for (size_t x = 0; x <= a.size(); ++x)
                    for (size_t y = 0; y <= name.size(); ++y)
                        if (x == 0 || y == 0)
                            d[x][y] = static_cast<int> (x + y);
                        else
                        {
                            d[x][y] = std::min ({ d[x - 1][y] + 1, d[x][y - 1] + 1, d[x - 1][y - 1] + (a[x - 1] == name[y - 1] ? 0 : 1) });
                            if (x > 1 && y > 1 && a[x - 1] == name[y - 2] && a[x - 2] == name[y - 1])
                                d[x][y] = std::min (d[x][y], d[x - 2][y - 2] + 1);
                        }
                if (d[a.size()][name.size()] < nearest && ! m.entries[e].common)
                {
                    nearest = d[a.size()][name.size()];
                    near = e;
                }
            }
            if (near && nearest > 0)
            {
                auto r = made (*near);
                r.start = at;
                r.length = said.length();
                r.guessed = true;
                return r;
            }
        }
        const int space = said.indexOfChar (' ');
        if (space < 0)
            return std::nullopt;
        at += space + 1;
        said = said.substring (space + 1);
    }
}
std::optional<MusicName> musicCalled (const String& name, bool artistsOnly)
{
    const auto& m = theMap();
    const auto k = keyOf (name).toStdString();
    if (const auto it = m.artists.find (k); it != m.artists.end())
        return made (it->second);
    if (! artistsOnly)
        if (const auto it = m.genres.find (k); it != m.genres.end())
            return made (it->second);
    return std::nullopt;
}
String unknownName (const String& text)
{
    static const std::wregex type (L"^(?:.*\\b(?:an?|some|make|me|another|like|do|want|need)\\s+)?((?:[^\\s,.!?]+\\s+){0,3}?[^\\s,.!?]+)[- ]type (?:beat|song|track|instrumental|loop|thing)s?\\b", std::regex::icase),
        like (L"^(?:(?:can|could|please|you|now|i|want|need|would|like|to|me|us|make|give|create|cook|up|write|do|produce|build|a|an|some|another|new|full|whole) )*(?:beat|song|track|something|instrumental|music)s? (?:like|by|in the style of|inspired by) (?!an? |the (?!artist|rapper|band|producer|singer)|it|this|that|what)(?:the (?:artist|rapper|band|producer|singer) )?((?:[^\\s,.!?]+ ){0,3}[^\\s,.!?]+)$", std::regex::icase);
    const std::wstring w (text.trim().trimCharactersAtEnd (".!? ").toWideCharPointer());
    std::wsmatch m;
    if (! std::regex_search (w, m, type) && ! std::regex_search (w, m, like))
        return {};
    // the words that describe, rather than name
    static const std::wregex plain (L"an?|the|some|new|old|other|another|different|same|cool|nice|good|great|best|better|hard|harder|soft|chill|sad|happy|angry|dark|darker|bright|evil|scary|spooky|creepy|epic|calm|slow|fast|simple|crazy|weird|random|unique|original|catchy|melodic|emotional|aggressive|"
                                    L"dreamy|spacey|bouncy|groovy|smooth|deep|heavy|light|clean|dirty|lazy|sexy|romantic|love|heartbreak|party|club|summer|winter|christmas|halloween|night|late|morning|driving|gym|workout|study|sleep|gaming|game|movie|tiktok|viral|modern|vintage|retro|future|futuristic|"
                                    L"underground|mainstream|commercial|radio|freestyle|storytelling|motivational|inspirational|uplifting|energetic|hype|mellow|relaxed|relaxing|street|gangsta|gangster|luxury|expensive|cheap|professional|pro|basic|full|short|long|quick|big|small|huge|little|bit|of|my|your|own|this|that|it|one|"
                                    L"type|beat|kind|sort|piano|guitar|flute|violin|strings?|synth|bell|bells|choir|vocal|sample|sampled|bass|808s?|drums?|drumless|orchestral|acoustic|electric|electronic|\\d+|bpm|minor|major|and|or|with|in|at|for|to|me|us|you|we|i|very|really|super|so|more|less|fire|sick|insane|hot|vibey|vibe|moody|"
                                    L"east|west|north|south|coast|uk|us|american|european|80'?s|90'?s|2000'?s|70'?s|60'?s|[12][09]\\d\\ds?|loud|quiet|minimal|busy|before|earlier|last|first|second|next|previous", std::regex::icase);
    auto name = StringArray::fromTokens (String (m.str (1).c_str()), " ", "");
    while (! name.isEmpty() && std::regex_match (std::wstring (name[0].toWideCharPointer()), plain))
        name.remove (0);
    while (! name.isEmpty() && std::regex_match (std::wstring (name[name.size() - 1].toWideCharPointer()), plain))
        name.remove (name.size() - 1);
    return name.joinIntoString (" ");
}
MusicCount musicCount() { return theMap().count; }
const std::vector<Style>& mapStyles() { return theMap().styles; }
} // namespace bb::assistant
