#include "graph/Compose.h"

#include "graph/Voices.h"
#include "model/JsValue.h"
#include "model/Lookup.h"

#include <algorithm>
#include <cmath>
#include <regex>

namespace bb::graph
{
namespace
{
juce::String u (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
std::wstring wide (const juce::String& s) { return s.toWideCharPointer(); }
juce::String number (double v)
{
    if (std::abs (v - std::round (v)) < 1e-9)
        return juce::String (static_cast<int> (std::round (v)));
    return juce::String (v, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

struct Feel
{
    const char* id;
    std::vector<int> minor, major; // the notes it uses, in semitones over the key note of a minor and of a major song
    bool own = false;              // notes that aren't in the song's key
    int octave = 12;
    double rate = 2;               // notes a beat
    double fade = 1.5;             // how fast each one dies away
    Sound sound = Sound::triangle;
    double volume = .45, grit = 0;
    int drift = 0;                 // -1: tends to fall, 1: to rise
    int leaps = 2;                 // how often it jumps, out of 10
    std::vector<const char*> rhythms; // "" : every one
    std::vector<int> chords;       // roots in a minor song
};
const std::vector<Feel>& feels()
{
    // (a happy tune in a minor song uses the major chord that shares its notes, a sad one in a major song the minor one)
    static const std::vector<Feel> all {
        { "", { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 }, false, 12, 2, 1.5, Sound::triangle, .45, 0, 0, 3, { "", "{euclid(5, 8, 2x)}", "{{2x} < 0.8}" }, { 0, -4, 3, -2 } },
        { "happy", { 3, 5, 7, 10, 12 }, { 0, 2, 4, 7, 9 }, false, 12, 2, 2.2, Sound::square, .32, 0, 0, 4, { "", "{euclid(5, 8, 2x)}", "{euclid(6, 8, 2x)}" }, { 3, -2, 0, -4 } },
        { "sad", { 0, 2, 3, 5, 7, 8, 10 }, { -3, -1, 0, 2, 4, 5, 7 }, false, 12, 1, .8, Sound::bell, .4, 0, -1, 2, { "" }, { 0, -4, -7, -5 } },
        { "dark", { 0, 1, 3, 7, 8 }, { 0, 1, 3, 7, 8 }, true, 0, 2, 1.8, Sound::saw, .38, .25, 0, 2, { "{{2x} < 0.6}", "{euclid(5, 8, 2x)}" }, { 0, 0, 1, 0 } },
        { "dreamy", { 0, 3, 7, 10, 14 }, { 0, 4, 7, 11, 14 }, false, 12, 1, .5, Sound::bell, .38, 0, 0, 5, { "" }, { 0, 3, -4, -2 } },
        { "calm", { 0, 3, 5, 7, 10 }, { 0, 2, 4, 7, 9 }, false, 12, 1, .7, Sound::triangle, .45, 0, 0, 1, { "", "{euclid(3, 4, x)}" }, { 0, -4, 3, -2 } },
        { "epic", { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 5, 7, 9, 11 }, false, 12, 1, .4, Sound::saw, .36, .15, 1, 4, { "" }, { 0, -4, 3, -2 } },
        { "angry", { 0, 1, 3, 6, 7 }, { 0, 1, 3, 6, 7 }, true, 12, 4, 1.6, Sound::square, .32, .5, 0, 4, { "{euclid(7, 16, 4x)}", "{euclid(9, 16, 4x)}" }, { 0, 0, 1, -2 } },
        { "mysterious", { 0, 2, 4, 6, 8, 10 }, { 0, 2, 4, 6, 8, 10 }, true, 12, 2, 1.1, Sound::bell, .38, 0, 0, 4, { "{euclid(5, 8, 2x)}", "" }, { 0, 2, -2, 0 } },
        { "eastern", { 0, 1, 4, 5, 7, 8, 10 }, { 0, 1, 4, 5, 7, 8, 10 }, true, 12, 4, 1.2, Sound::saw, .32, .1, 0, 1, { "{euclid(11, 16, 4x)}", "{euclid(9, 16, 4x)}" }, { 0, 1, 0, -2 } },
        { "jazzy", { 0, 3, 5, 6, 7, 10 }, { 0, 2, 3, 4, 7, 9 }, true, 12, 4, 1.6, Sound::organ, .36, 0, 0, 3, { "{euclid(7, 16, 4x)}", "{euclid(5, 16, 4x)}" }, { 5, -2, 3, 0 } },
        { "bouncy", { 0, 3, 5, 7, 10 }, { 0, 2, 4, 7, 9 }, false, 12, 4, 3, Sound::square, .32, 0, 0, 5, { "{euclid(5, 16, 4x)}", "{euclid(7, 16, 4x)}", "{hit(mod(4x, 8), 0, 3, 6)}" }, { 0, -4, 3, -2 } },
        { "gaming", { 0, 3, 5, 7, 10, 12 }, { 0, 4, 5, 7, 9, 12 }, false, 24, 4, 1, Sound::square, .26, 0, 0, 5, { "", "{{4x} < 0.7}" }, { 0, -4, 3, -2 } }
    };
    return all;
}
const Feel& feelOf (const juce::String& id)
{
    for (auto& f : feels())
        if (id == f.id)
            return f;
    return feels().front();
}
bool isMinor (const Tune& t) { return t.scale[3] || ! t.scale[4]; }

juce::String listOf (const std::vector<int>& n)
{
    juce::StringArray a;
    for (const int v : n)
        a.add (juce::String (v));
    return a.joinIntoString (", ");
}

// the chords a sheet moves through already: "pick(x/2, 0, -4, 3, -2)"
juce::String chordsIn (const Sheet& s)
{
    static const std::wregex re (LR"(pick\(x/([248]),((\s*-?\d+\s*,)*\s*-?\d+\s*)\))");
    for (auto& l : s.lines)
    {
        std::wsmatch m;
        const auto text = wide (l.y);
        if (std::regex_search (text, m, re))
        {
            // (its steps, from the first one)
            const auto values = juce::StringArray::fromTokens (juce::String (m[2].str().c_str()), ",", "");
            std::vector<int> n;
            for (auto& v : values)
                n.push_back (v.trim().getIntValue());
            const int first = n.front();
            for (auto& v : n)
            {
                v -= first;
                if (v < -7)
                    v += 12;
            }
            return "pick(x/" + juce::String (m[1].str().c_str()) + ", " + listOf (n) + ")";
        }
    }
    return {};
}

bool alikeExcept (const juce::String& a, const juce::String& b, double apart)
{
    // (compared by what they give: at many places, with other lines at 0)
    const std::vector<std::vector<double>> lines (mostLines, std::vector<double> (Formula::block, 0.0));
    const Formula f (a, mostLines), g (b, mostLines);
    if (f.problem().isNotEmpty() || g.problem().isNotEmpty() || f.empty() || g.empty())
        return false;
    std::array<double, Formula::block> x, p, q;
    for (int from = 0; from < 4; ++from)
    {
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = (from * Formula::block + static_cast<double> (i)) * .03137;
        Formula::Inputs in;
        in.x = x.data();
        in.sliders = { 1.3, .7, 2.1, .4 };
        in.lines = &lines;
        f.run (in, Formula::block, p.data());
        g.run (in, Formula::block, q.data());
        for (size_t i = 0; i < x.size(); ++i)
            if (std::isnan (p[i]) != std::isnan (q[i]) || (! std::isnan (p[i]) && std::abs (p[i] + apart - q[i]) > 1e-6 * (1 + std::abs (p[i]))))
                return false;
    }
    return true;
}

// a rule at the end, " {...}": where it starts (the length: there is none)
int ruleAt (const juce::String& y)
{
    const auto t = y.trimEnd();
    if (! t.endsWithChar ('}'))
        return y.length();
    int deep = 0;
    for (int i = t.length(); --i >= 0;)
    {
        deep += t[i] == '}' ? 1 : t[i] == '{' ? -1 : 0;
        if (deep == 0)
            return i;
    }
    return y.length();
}
} // namespace

const std::vector<Mood>& moods()
{
    static const std::vector<Mood> all {
        { "happy", "happ(?:y|ier|iest)|cheer(?:y|ful)|joy(?:ful|ous)?|upbeat|uplifting|sunny|bright|fun|playful|summer\\w*|positive|major" },
        { "sad", "sad(?:der|dest)?|melanchol\\w*|emotional|heartbr\\w*|depress\\w*|cry(?:ing)?|lonely|tragic|moody|nostalgic|minor|sorrow\\w*|romantic" },
        { "dark", "dark(?:er|est)?|evil|scary|creepy|spooky|horror|sinister|menacing|ominous|gothic|phonk|drill|trap" },
        { "dreamy", "dream(?:y|ier|like)?|ethereal|float(?:y|ing)|spac(?:e|ey|y)|magical|ambient|heavenly|airy|cloud\\w*" },
        { "calm", "calm(?:er)?|chill(?:er|ed)?|relax\\w*|peaceful|soft|gentle|mellow|lo.?fi|soothing|sleepy|quiet|simple" },
        { "epic", "epic|cinematic|heroic|big|huge|powerful|dramatic|triumphant|anthem\\w*|trance|festival" },
        { "angry", "angr(?:y|ier)|aggressive|hard(?:er)?|intense|violent|rage|metal|hardtekk|hardstyle|brutal|heav(?:y|ier)" },
        { "mysterious", "myster\\w*|weird|strange|alien|odd|eerie|surreal|sci.?fi|trippy|psychedelic|experimental" },
        { "eastern", "eastern|arab\\w*|oriental|egypt\\w*|desert|middle.?east\\w*|indian|exotic|persian|turkish|spanish|flamenco|phrygian" },
        { "jazzy", "jazz(?:y|ier)?|blues(?:y)?|funk(?:y|ier)?|soul(?:ful)?|groov(?:y|ier)|r&?b|smooth" },
        { "bouncy", "bounc(?:y|ier)|catch(?:y|ier)|groove|danc(?:e|ey|eable)|energetic|house|pop|staccato|jersey|garage" },
        { "gaming", "gam(?:e|ing)|video.?game|8.?bit|chip.?tune|arcade|retro|nintendo|console|pixel" }
    };
    return all;
}

std::vector<Line> compose (const Wish& w, const Sheet& sheet, const Tune& t, juce::Random& rnd)
{
    const auto& f = feelOf (w.mood);
    const bool minor = isMinor (t);
    const auto& notes = minor ? f.minor : f.major;
    const auto n = static_cast<int> (notes.size());
    const auto up = [&] (int step) { const int o = static_cast<int> (std::floor (static_cast<double> (step) / n)); return notes[static_cast<size_t> (step - o * n)] + 12 * o; };
    const auto rhythm = juce::String (f.rhythms[static_cast<size_t> (rnd.nextInt (static_cast<int> (f.rhythms.size())))]);
    const auto withRule = [] (const juce::String& y, const juce::String& rule) { return rule.isEmpty() ? y : y + " " + rule; };
    const auto title = [&f] (const juce::String& what)
    {
        const auto m = juce::String (f.id);
        return m.isEmpty() ? what : m.substring (0, 1).toUpperCase() + m.substring (1) + " " + what.toLowerCase();
    };
    auto roots = chordsIn (sheet);
    if (roots.isEmpty())
    {
        auto c = f.chords;
        if (! minor && ! f.own) // (the same moves as chords of a major song)
            c = juce::String (f.id) == "sad" ? std::vector<int> { -3, -7, 0, -5 } : std::vector<int> { 0, -5, -3, 5 };
        roots = "pick(x/" + juce::String (sheet.bars >= 4 ? 4 : 2) + ", " + listOf (c) + ")";
    }
    const auto base = [] (int octave) { return octave == 0 ? juce::String() : juce::String (octave) + " + "; };
    const auto fading = [] (double how, const juce::String& over) { return "e^(-" + number (how) + "{" + over + "})"; };

    if (w.part == Part::wave)
    {
        static constexpr std::array<int, 4> first { 2, 3, 4, 5 }, second { 3, 5, 7, 8 };
        const int a = first[static_cast<size_t> (rnd.nextInt (4))], b = second[static_cast<size_t> (rnd.nextInt (4))];
        const auto y = base (f.octave) + juce::String (5 + rnd.nextInt (5)) + u ("sin(πx/") + juce::String (a) + ")" + (a != b ? u (" · cos(πx/") + juce::String (b) + ")" : juce::String());
        return { { title ("Wave"), y, fading (f.fade, f.rate >= 2 ? "2x" : "x"), f.sound, f.volume, f.grit, true, true } }; // (it steps through the key: a slide isn't a tune)
    }
    if (w.part == Part::arpeggio)
    {
        // the chord's notes up and down, on each chord
        const int third = minor || f.own ? 3 : 4;
        const std::vector<std::vector<int>> shapes { { 0, third, 7, 12 }, { 0, third, 7, 12, 7, third }, { 0, 7, 12, 12 + third }, { 0, 7, third, 12, 7, 12 + third, 12, 7 }, { 12, 7, third, 0 } };
        const auto& shape = shapes[static_cast<size_t> (rnd.nextInt (static_cast<int> (shapes.size())))];
        const bool slow = f.rate < 2;
        const juce::String each = slow ? "2x" : "4x";
        return { { title ("Arpeggio"), base (f.octave) + "pick(" + each + ", " + listOf (shape) + ") + " + roots, fading (f.fade * 1.2, each), f.sound, f.volume * .9, f.grit, ! f.own, true } };
    }
    if (w.part == Part::bass)
    {
        const auto id = juce::String (f.id);
        const bool deep = id == "dark" || id == "angry";
        const std::vector<const char*> rules { "{{x} >= 0.5}", "{euclid(3, 8, 2x)}", "{hit(mod(4x, 8), 0, 3, 6)}", "{{2x} < 0.8}", "{euclid(5, 16, 4x)}" };
        if (deep || f.rate < 2) // long notes, with a knock at the start
        {
            const juce::String over = sheet.bars >= 4 ? "x/2" : "x";
            return { { title ("Bass"), "-12 + " + roots + (deep ? " + 14e^(-40{" + over + "})" : juce::String()), "1 - 0.6{" + over + "}", Sound::sine, .6, deep ? .45 : .2, false, true } };
        }
        return { { title ("Bass"), "-12 + " + roots + " " + rules[static_cast<size_t> (rnd.nextInt (static_cast<int> (rules.size())))], fading (std::max (1.0, f.fade * .6), "2x"), id == "gaming" ? Sound::triangle : Sound::saw, .5, .15, false, true } };
    }
    if (w.part == Part::chords)
    {
        const int at = static_cast<int> (sheet.lines.size()) + 1;
        const auto root = "y" + juce::String (at);
        const bool sharp = f.rate > 1;
        const auto rule = sharp ? juce::String (rnd.nextBool() ? "{euclid(5, 16, 4x)}" : "{euclid(3, 8, 2x)}") : juce::String();
        const auto loud = sharp ? fading (1.4, "4x") : juce::String (sheet.bars >= 4 ? "min(1, 6{x/4}) (1 - 0.5{x/4})" : "min(1, 6{x/2}) (1 - 0.5{x/2})");
        const auto s = sharp ? Sound::organ : f.sound == Sound::bell ? Sound::triangle : f.sound;
        const double v = s == Sound::saw || s == Sound::square ? .2 : .28;
        // (in key: the third is a major or a minor one as the song's key has it)
        return { { title ("Chord"), withRule (base (f.octave == 24 ? 12 : f.octave) + roots, rule), loud, s, v, 0, true, true },
                 { "Its third", root + " + 4", loud, s, v * .9, 0, true, true },
                 { "Its fifth", root + " + 7", loud, s, v * .9, 0, true, true } };
    }

    // a melody: a phrase, and the same one again with another ending
    const int beats = static_cast<int> (sheet.beats()), many = std::clamp (static_cast<int> (f.rate * std::min (beats, 8)), 4, 16), half = many / 2;
    std::vector<int> steps;
    const int low = -2, high = n + 3;
    for (int go = 0; go < 40; ++go)
    {
        steps.clear();
        int at = std::array { 0, 2, n > 4 ? 4 : 3 }[static_cast<size_t> (rnd.nextInt (3))] + (f.drift < 0 ? 2 : 0);
        int leapt = 0;
        for (int i = 0; i < half; ++i)
        {
            steps.push_back (at);
            int move = leapt != 0 ? (leapt > 0 ? -1 : 1) // (after a jump it comes back a step)
                     : rnd.nextInt (10) < f.leaps ? (rnd.nextBool() ? 1 : -1) * (2 + rnd.nextInt (3))
                     : rnd.nextInt (10) < 2 ? 0 : rnd.nextBool() ? 1 : -1;
            if (f.drift != 0 && rnd.nextInt (3) == 0)
                move = f.drift;
            leapt = std::abs (move) > 1 ? move : 0;
            at += move;
            if (at < low || at > high)
                at = at < low ? low + 1 : high - 1;
        }
        // (one that goes somewhere: a few different notes, and never three the same in a row or back and forth)
        auto kinds = steps;
        std::sort (kinds.begin(), kinds.end());
        const auto different = std::unique (kinds.begin(), kinds.end()) - kinds.begin();
        bool dull = different < std::min (4, half - 1);
        for (size_t i = 2; i < steps.size(); ++i)
            dull = dull || (steps[i] == steps[i - 1] && steps[i] == steps[i - 2]) || (i > 2 && steps[i] == steps[i - 2] && steps[i - 1] == steps[i - 3]);
        if (! dull)
            break;
    }
    auto line = steps;
    line.insert (line.end(), steps.begin(), steps.end());
    // the first time it ends open, the second time at home
    const int turn = std::max (1, half / 4);
    for (int i = 0; i < turn; ++i)
        line[static_cast<size_t> (many - 1 - i)] = i == 0 ? (f.drift > 0 ? n : 0) : line[static_cast<size_t> (many - 1 - i)] + (rnd.nextBool() ? 1 : -1);
    if (line[static_cast<size_t> (half - 1)] == 0 || line[static_cast<size_t> (half - 1)] == n)
        line[static_cast<size_t> (half - 1)] += 1;
    std::vector<int> values;
    for (const int s : line)
        values.push_back (up (s));
    const auto each = number (f.rate) == "1" ? juce::String ("x") : number (f.rate) + "x";
    return { { title ("Melody"), withRule (base (f.octave) + "pick(" + each + ", " + listOf (values) + ")", rhythm), fading (f.fade, each), f.sound, f.volume, f.grit, ! f.own, true } };
}

std::optional<juce::String> moved (const juce::String& y, double by)
{
    if (y.trim().isEmpty())
        return {};
    const int cut = ruleAt (y);
    const auto body = y.substring (0, cut).trim(), rule = y.substring (cut).trim();
    const auto end = rule.isEmpty() ? juce::String() : " " + rule;
    std::wsmatch m;
    const auto text = wide (body);
    const auto signedNumber = [] (double v, bool first) { return first ? number (v) : (v < 0 ? " - " : " + ") + number (std::abs (v)); };
    juce::StringArray tries;
    static const std::wregex start (LR"(^(-?\d+(?:\.\d+)?)(\s*[+\-].*)?$)"), last (LR"(^(.*\S)\s+([+\-])\s*(\d+(?:\.\d+)?)$)");
    if (std::regex_match (text, m, start))
    {
        const double v = std::stod (m[1].str()) + by;
        const auto rest = juce::String (m[2].str().c_str());
        if (v == 0 && rest.trim().startsWithChar ('+'))
            tries.add (rest.trim().substring (1).trim() + end);
        tries.add (number (v) + rest + end);
    }
    if (std::regex_match (text, m, last))
    {
        const double v = (m[2].str() == L"-" ? -1 : 1) * std::stod (m[3].str()) + by;
        tries.add (juce::String (m[1].str().c_str()) + (v == 0 ? juce::String() : signedNumber (v, false)) + end);
    }
    tries.add (body + signedNumber (by, false) + end);
    tries.add (y.trim() + signedNumber (by, false));
    tries.add ("(" + y.trim() + ")" + signedNumber (by, false));
    for (auto& t : tries)
        if (alikeExcept (y, t, by))
            return t;
    return {};
}

juce::String faster (const juce::String& s, double times)
{
    const auto letter = [] (juce::juce_wchar c) { return juce::CharacterFunctions::isLetter (c) && c != 0x3c0; };
    juce::String out;
    for (int i = 0; i < s.length(); ++i)
    {
        const auto c = s[i];
        if (c != 'x' || (i > 0 && letter (s[i - 1]) && ! s.substring (0, i).endsWith ("pi")) || letter (s[i + 1]))
        {
            out << juce::String::charToString (c);
            continue;
        }
        // the number in front of it ("4x") and the one under it ("x/2")
        double k = 1;
        const auto digits = out.trimCharactersAtEnd ("0123456789.");
        const auto before = out.substring (digits.length());
        // ("x^2" and "1/x": it is one thing there)
        const bool whole = s[i + 1] == '^' || (before.isEmpty() && digits.trimEnd().endsWithChar ('/')) || (before.isNotEmpty() && digits.trimEnd().endsWithChar ('/')) || digits.trimEnd().endsWithChar ('^')
                        || (before.isNotEmpty() && digits.isNotEmpty() && letter (digits.getLastCharacter()) && ! digits.endsWith ("pi")); // ("y1 x")
        if (whole)
        {
            out << "(" << number (times) << "x)";
            continue;
        }
        if (before.isNotEmpty())
        {
            k = before.getDoubleValue();
            out = digits;
        }
        int e = i + 1;
        if (s[e] == '/')
        {
            int d = e + 1;
            while (juce::CharacterFunctions::isDigit (s[d]) || s[d] == '.')
                ++d;
            if (const double under = s.substring (e + 1, d).getDoubleValue(); under > 0 && s[d] != '^' && ! letter (s[d]) && s[d] != '(')
            {
                k /= under;
                i = d - 1;
            }
        }
        k *= times;
        if (std::abs (k - 1) < 1e-9)
            out << "x";
        else if (const double under = 1 / k; k < 1 && std::abs (under - std::round (under)) < 1e-9)
            out << "x/" << number (under);
        else
            out << number (k) << "x";
    }
    return out;
}

juce::String limited (const juce::String& y, const juce::String& rule)
{
    const int cut = ruleAt (y);
    const auto old = y.substring (cut).trim();
    // (only a rule about when it sounds is replaced; "{x}" is a value)
    if (old.isNotEmpty() && (old.contains ("euclid") || old.contains ("hit") || old.contains ("mod") || old.containsAnyOf (u ("<>=≤≥"))))
        return (y.substring (0, cut).trim() + " " + rule).trim();
    return (y.trim() + " " + rule).trim();
}

bool repeat (Line& l, double beats)
{
    static const std::wregex rule (LR"(^\{\s*x\s*(?:>=?|\u2265)\s*(\d+(?:\.\d+)?)\s*\}$)");
    const int cut = ruleAt (l.y);
    std::wsmatch m;
    const auto text = wide (l.y.substring (cut).trim());
    if (! std::regex_match (text, m, rule))
        return false;
    const double from = std::stod (m[1].str()), length = beats - from;
    if (from <= 0 || length < .25)
        return false;
    // the same as it was where it sounded, and the same again before that: "x - 6" is the time since it began
    const auto over = "mod(x, " + number (length) + ")";
    const auto again = [&] (const juce::String& s)
    {
        const auto w = std::regex_replace (wide (s), std::wregex (std::wstring (LR"(\(\s*x\s*[-\u2212]\s*)") + std::wstring (number (from).replace (".", "\\.").toWideCharPointer()) + LR"(\s*\))"), std::wstring (over.toWideCharPointer()));
        const juce::String neat (w.c_str());
        const auto same = [&] (const juce::String& now)
        {
            const Formula f (s, mostLines), g (now, mostLines);
            if (f.problem().isNotEmpty() || g.problem().isNotEmpty() || g.empty())
                return false;
            const std::vector<std::vector<double>> lines (mostLines, std::vector<double> (Formula::block, 0.0));
            std::array<double, Formula::block> x, first, p, q;
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = from + (static_cast<double> (i) + .5) * length / Formula::block;
            Formula::Inputs in;
            in.lines = &lines;
            in.x = x.data();
            f.run (in, Formula::block, p.data());
            g.run (in, Formula::block, q.data());
            // (and one round earlier)
            for (size_t i = 0; i < x.size(); ++i)
                first[i] = x[i] - length;
            std::array<double, Formula::block> r;
            in.x = first.data();
            g.run (in, Formula::block, r.data());
            for (size_t i = 0; i < x.size(); ++i)
                if (std::isnan (p[i]) != std::isnan (q[i]) || std::abs (p[i] - q[i]) > 1e-6 * (1 + std::abs (p[i])) || (first[i] >= 0 && std::abs (p[i] - r[i]) > 1e-6 * (1 + std::abs (p[i]))))
                    return false;
            return true;
        };
        if (same (neat))
            return neat;
        // any other x: the moment of the first time that is as far in
        juce::String out;
        for (int i = 0; i < s.length(); ++i)
        {
            const bool lone = s[i] == 'x' && ! (i > 0 && juce::CharacterFunctions::isLetter (s[i - 1]) && s[i - 1] != 0x3c0 && ! s.substring (0, i).endsWith ("pi")) && ! juce::CharacterFunctions::isLetter (s[i + 1]);
            out << (lone ? "(" + number (from) + " + " + over + ")" : juce::String::charToString (s[i]));
        }
        return out;
    };
    // (a round that doesn't fit the graph's length begins part of the way through: every start is a whole round before the end)
    if (std::abs (std::remainder (from, length)) > 1e-9)
        return false;
    l.y = again (l.y.substring (0, cut).trim());
    if (l.loud.isNotEmpty())
        l.loud = again (l.loud);
    return true;
}

void makeAudible (Sheet& s, int line, const Tune& t)
{
    auto& loud = s.lines[static_cast<size_t> (line)].loud;
    const auto part = Score (s, t).silentPart (line);
    if (! part)
        return;
    // "(x - 6)/2" was for one riser at the end: the same rise, every time round
    if (const double from = part->second, length = s.beats() - from; part->first == 0 && length > 0 && std::abs (std::remainder (from, length)) < 1e-9)
    {
        const auto was = loud;
        const std::wregex since (std::wstring (LR"(\(\s*x\s*[-\u2212]\s*)") + std::wstring (number (from).replace (".", "\\.").toWideCharPointer()) + LR"(\s*\))");
        loud = juce::String (std::regex_replace (wide (loud), since, std::wstring (("mod(x, " + number (length) + ")").toWideCharPointer())).c_str());
        const Score now (s, t);
        if (loud != was && now.problem (line).isEmpty() && ! now.silentPart (line))
            return;
    }
    loud = {};
}

namespace
{
struct Seen { double low = 1e9, high = -1e9, mean = 0; int notes = 0; bool slides = false; double length = 0; };
Seen seen (const Score& s, int line, const std::vector<Voice>& v)
{
    Seen r;
    for (auto& one : v)
        for (auto& n : one.notes)
        {
            const double h = n.pitch - s.tune().root();
            r.low = std::min (r.low, h);
            r.high = std::max (r.high, h);
            r.mean += h;
            r.length += n.length;
            ++r.notes;
        }
    if (r.notes > 0)
    {
        r.mean /= r.notes;
        r.length /= r.notes;
    }
    const auto snd = s.sheet().lines[static_cast<size_t> (line)].sound;
    r.slides = ! v.empty() && ! v.front().holds && snd != Sound::noise && snd != Sound::wave;
    return r;
}
} // namespace

bool isDrum (const Score& s, int line)
{
    const auto& l = s.sheet().lines[static_cast<size_t> (line)];
    if (l.sound == Sound::noise)
        return true;
    const auto r = seen (s, line, voices (s, line, 8000));
    return r.notes > 0 && r.slides && r.mean < -5 && r.high - r.low < 1 && r.length <= 4.1;
}

Part partOf (const Score& s, int line)
{
    const auto r = seen (s, line, voices (s, line, 8000));
    return r.notes > 0 && r.mean < 0 ? Part::bass : Part::melody;
}

juce::String describe (const Score& s, int i)
{
    const auto& l = s.sheet().lines[static_cast<size_t> (i)];
    if (const auto p = s.problem (i); p.isNotEmpty())
        return "It can't be read yet: " + p + ".";
    const auto v = voices (s, i, 8000);
    if (v.empty())
        return "It is silent: its curve has no part that sounds.";
    const auto quiet = s.silentPart (i);
    const auto r = seen (s, i, v);
    const auto name = [&] (double h) { return model::sciName (s.tune().root() + juce::roundToInt (h)); };
    juce::StringArray say;
    const double each = static_cast<double> (r.notes) / s.sheet().bars;
    const auto count = r.notes == 1 ? juce::String ("one long sound") : juce::String (juce::roundToInt (std::max (1.0, each))) + (l.sound == Sound::noise ? " hits" : " notes") + " a bar";
    const auto snd = juce::String (sounds()[static_cast<size_t> (l.sound)].name).toLowerCase();
    if (l.sound == Sound::wave)
        say.add ("The curve is the sound wave itself.");
    else if (l.sound == Sound::noise)
        say.add ("Noise, " + count + (r.mean >= 25 ? ": high up, like a hi-hat." : r.mean > 4 ? ": in the middle, like a clap or a snare." : ": low, like wind or a rumble."));
    else if (r.slides && r.mean < -5 && r.high - r.low < 1)
        say.add ("A " + snd + " that drops from high to low very fast, " + count + ": a kick drum.");
    else
        say.add ((snd.startsWith ("o") ? "An " : "A ") + snd + ", " + count + (r.high - r.low < .5 ? ", all on " + name (r.low) : ", from " + name (r.low) + " to " + name (r.high)) + (r.slides ? ", sliding." : "."));
    // the parts of the equation, in words
    const auto y = l.y.toLowerCase();
    const auto has = [&y] (const char* re) { return std::regex_search (wide (y), std::wregex (wide (juce::String (juce::CharPointer_UTF8 (re))))); };
    juce::StringArray how;
    std::wsmatch m;
    const auto text = wide (y);
    if (std::regex_search (text, m, std::wregex (LR"(pick\(([\d.]*)x(?:/([\d.]+))?,)")))
    {
        const double k = (m[1].length() > 0 ? std::stod (m[1].str()) : 1) / (m[2].length() > 0 ? std::stod (m[2].str()) : 1);
        how.add ("pick plays a list of notes in turn, " + (k >= 1 ? number (k) + " a beat" : "a new one every " + number (1 / k) + " beats"));
    }
    if (has ("floor|⌊"))
        how.add ("floor makes steps out of a smooth curve");
    if (has ("sin|cos"))
        how.add ("sin and cos make it go up and down in waves");
    if (has ("e\\^\\(?-"))
        how.add ("e^(-...) is something that falls away fast");
    if (has ("rand"))
        how.add ("rand gives a surprise at every step");
    if (text.find (L"since(") != std::wstring::npos)
        how.add ("since is the time from the last hit in its list");
    if (std::regex_search (text, m, std::wregex (LR"(euclid\((\d+),\s*(\d+))")))
        how.add ("euclid spreads " + juce::String (m[1].str().c_str()) + " hits over " + juce::String (m[2].str().c_str()) + " steps");
    if (has ("hit\\("))
        how.add ("hit names the steps it plays on");
    if (std::regex_search (text, m, std::wregex (LR"(y(\d+))")))
        how.add ("it follows line " + juce::String (m[1].str().c_str()));
    if (! how.isEmpty())
        say.add ("How it works: " + how.joinIntoString ("; ") + ".");
    if (l.inKey && l.sound != Sound::noise && l.sound != Sound::wave)
        say.add ("In key is on, so every note fits your song.");
    if (quiet)
        say.add ("From beat " + number (quiet->first) + " to " + number (quiet->second) + " there is no sound, because how loud is 0 there.");
    if (! l.on)
        say.add ("It is switched off.");
    return say.joinIntoString (" ");
}

Sheet changed (const Sheet& now, const juce::var& a)
{
    if (js::get (a, "lines").isArray())
        return Sheet::from (a);
    auto base = now.toVar();
    for (auto* k : { "title", "bars", "bpm", "k" })
        if (js::has (a, k))
            js::set (base, k, js::get (a, k));
    auto* lines = js::get (base, "lines").getArray();
    const auto find = [&] (const juce::var& which)
    {
        const auto text = which.toString().trim();
        const auto digits = text.trimCharactersAtStart ("yYline ");
        if (digits.containsOnly ("0123456789") && digits.isNotEmpty())
            return digits.getIntValue() - 1;
        for (int i = 0; i < lines->size(); ++i)
            if (js::get ((*lines)[i], "name").toString().equalsIgnoreCase (text))
                return i;
        return -1;
    };
    // (found before anything moves)
    std::vector<int> gone;
    if (const auto* r = js::get (a, "remove").getArray())
        for (auto& x : *r)
            if (const int i = find (x); i >= 0 && i < lines->size())
                gone.push_back (i);
    if (const auto* c = js::get (a, "change").getArray())
        for (auto& x : *c)
            if (const int i = find (js::get (x, "line")); i >= 0 && i < lines->size())
                for (auto* k : { "name", "y", "v", "snd", "vol", "grit", "key", "on" })
                    if (js::has (x, k))
                        js::set (lines->getReference (i), k, js::get (x, k));
    if (const auto* add = js::get (a, "add").getArray())
        for (auto& x : *add)
            lines->add (x);
    auto out = Sheet::from (base);
    std::sort (gone.begin(), gone.end());
    gone.erase (std::unique (gone.begin(), gone.end()), gone.end());
    for (size_t i = gone.size(); i-- > 0;)
        if (gone[i] < static_cast<int> (out.lines.size()))
            out.removeLine (gone[i]);
    return out;
}
} // namespace bb::graph
