#include "assistant/Helper.h"

#include "assistant/Prompt.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/SoundCatalog.h"

#include <BinaryData.h>

#include <regex>

namespace bb::assistant
{
namespace
{
using js::obj;

struct Nav
{
    std::wregex re;
    juce::var steps;
    juce::String say;
};
const std::vector<Nav>& nav()
{
    static const std::vector<Nav> list = []
    {
        std::vector<Nav> out;
        const auto& cat = model::SoundCatalog::builtIn();
        const auto v = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::assistantnav_json, BinaryData::assistantnav_jsonSize));
        for (auto& e : *v.getArray())
            out.push_back ({ std::wregex (std::wstring (js::get (e, "re").toString().toWideCharPointer()), std::regex::ECMAScript), js::get (e, "steps"),
                             js::get (e, "say").toString().replace ("{{SOUND_COUNT}}", juce::String (static_cast<int> (cat.all().size())))
                                 .replace ("{{CAT_COUNT}}", juce::String (static_cast<int> (cat.categories().size()))) });
        return out;
    }();
    return list;
}

bool has (const juce::String& t, const wchar_t* re)
{
    return std::regex_search (std::wstring (t.toWideCharPointer()), std::wregex (re, std::regex::ECMAScript));
}

template <typename T>
const T& pick (const std::vector<T>& a, juce::Random& r)
{
    return a[static_cast<size_t> (r.nextInt (static_cast<int> (a.size())))];
}

// "in D minor", "f# major", "Bb min"
std::optional<std::pair<int, juce::String>> keyFrom (const juce::String& t)
{
    std::wsmatch m;
    const std::wstring w (t.toWideCharPointer());
    if (! std::regex_search (w, m, std::wregex (LR"(\b([a-g])\s*(#|sharp|b|flat)?\s*(major|minor|maj|min|m)\b)", std::regex::ECMAScript | std::regex::icase)))
        return std::nullopt;
    int k = *model::keyIndex (juce::String (m.str (1).c_str()).toUpperCase());
    const juce::String acc (m.str (2).c_str());
    if (acc == "#" || acc.equalsIgnoreCase ("sharp"))
        ++k;
    if (acc.equalsIgnoreCase ("b") || acc.equalsIgnoreCase ("flat"))
        --k;
    const juce::String q (m.str (3).c_str());
    return std::pair { (k + 12) % 12, q.startsWithIgnoreCase ("maj") ? juce::String ("major") : juce::String ("minor") };
}

std::vector<int> prog (const juce::String& scale, juce::Random& r)
{
    static const std::vector<std::vector<int>> major { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 3, 4, 0, 5 }, { 0, 3, 4, 3 } };
    static const std::vector<std::vector<int>> minor { { 0, 5, 2, 6 }, { 0, 3, 4, 0 }, { 0, 6, 5, 6 }, { 0, 5, 3, 4 } };
    return pick (scale == "major" ? major : minor, r);
}

juce::var note (int p, double s, double l, double v) { return juce::Array<juce::var> { p, s, l, v }; }

LocalReply localCore (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    const auto t = q.toLowerCase();
    const auto& NN = model::noteNames();
    const auto kf = keyFrom (t);
    const auto projScale = js::get (S, "scale").toString();
    const auto* ps = model::scaleSteps (projScale);
    const bool proj = projScale != "off" && ps != nullptr && ps->size() == 7;
    const int key = kf ? kf->first : proj ? static_cast<int> (js::toNumber (S, "key")) % 12 : 9;
    const juce::String scale = kf ? kf->second : proj ? projScale : juce::String ("minor");
    const auto keyName = NN[static_cast<size_t> (key)] + " " + scale;
    juce::Array<juce::var> acts;
    std::wsmatch bm;
    const std::wstring tw (t.toWideCharPointer());
    const bool bpm = std::regex_search (tw, bm, std::wregex (LR"((\d{2,3})\s*bpm)"));
    const bool ask = has (t.trim(), LR"(^(where|how|what|which|why|can you show|show me|is there)\b)");
    const bool make = ! ask;
    if (bpm)
    {
        const int b = std::stoi (bm.str (1));
        if (b >= 40 && b <= 240 && ! has (t, L"beat|drum|groove"))
            return { "Tempo set to " + juce::String (b) + " BPM.", { obj ({ { "do", "tempo" }, { "bpm", b } }) } };
    }
    if (make && has (t, L"beat|drum|groove|rhythm|pattern") && ! has (t, L"bass|melod|lead|hook|riff|chord"))
    {
        static const std::vector<std::pair<const char*, const char*>> tags { { "trap", "trap" }, { "house", "house" }, { "techno", "techno" }, { "boom", "hip hop" },
                                                                             { "hip", "hip hop" }, { "rap", "hip hop" }, { "reggaeton", "reggaeton" }, { "dembow", "reggaeton" },
                                                                             { "dnb", "drum and bass" }, { "drum and bass", "drum and bass" }, { "jungle", "drum and bass" },
                                                                             { "lofi", "lofi" }, { "lo-fi", "lofi" }, { "chill", "lofi" }, { "afro", "afro" } };
        const auto& grooves = model::SoundCatalog::builtInGrooves();
        const model::SoundCatalog::Groove* g = nullptr;
        for (auto& [w, tag] : tags)
            if (t.contains (w))
            {
                for (auto& x : grooves)
                    if (x.tag.contains (tag))
                    {
                        g = &x;
                        break;
                    }
                break;
            }
        if (g == nullptr)
            g = &pick (grooves, rnd);
        acts.add (obj ({ { "do", "newPattern" }, { "name", g->name } }));
        for (auto& [s, st] : g->parts)
            acts.add (obj ({ { "do", "steps" }, { "channel", s }, { "steps", st } }));
        acts.add (obj ({ { "do", "tempo" }, { "bpm", g->bpm } }));
        acts.add (obj ({ { "do", "swing" }, { "amount", g->swing } }));
        acts.add (obj ({ { "do", "mode" }, { "value", "pattern" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "rack" } }));
        return { "Here is a **" + g->name + "** groove (" + g->tag + ") at " + juce::String (g->bpm) + " BPM, in a new pattern. Press Space to hear it, then change any step you like.", acts };
    }
    if (make && has (t, L"chord|progression|harmon") && ! has (t, L"bass|melod|lead|hook|riff"))
    {
        const juce::String inst = has (t, L"key|piano|rhodes|keys") ? "keys" : "pad";
        const auto pr = prog (scale, rnd);
        const int base = 48 + key + (48 + key < 53 ? 12 : 0);
        juce::Array<juce::var> notes;
        for (size_t i = 0; i < pr.size(); ++i)
            for (int iv : model::triad (scale, pr[i]))
                notes.add (note (base + iv, static_cast<double> (i) * 8, 8, .75));
        acts.add (obj ({ { "do", "newPattern" }, { "name", "Chords " + NN[static_cast<size_t> (key)] + (scale == "minor" ? "m" : "") }, { "length", 32 } }));
        acts.add (obj ({ { "do", "notes" }, { "channel", inst }, { "notes", notes } }));
        acts.add (obj ({ { "do", "scale" }, { "key", NN[static_cast<size_t> (key)] }, { "scale", scale } }));
        acts.add (obj ({ { "do", "mode" }, { "value", "pattern" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "roll" } }));
        juce::StringArray names;
        for (int d : pr)
        {
            const auto tr = model::triad (scale, d);
            const int root = (key + tr[0]) % 12;
            const bool minor = tr[1] - tr[0] == 3, dim = tr[2] - tr[0] == 6;
            names.add (NN[static_cast<size_t> (root)] + (dim ? "dim" : minor ? "m" : ""));
        }
        return { "A " + keyName + " progression: **" + names.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x93 "))) + "**. That's four chords over two bars on the "
                     + (inst == "keys" ? "Keys" : "Pad") + ", in a new pattern. Press Space to hear it, then drag notes in the piano roll to try variations.",
                 acts };
    }
    if (make && has (t, L"bass"))
    {
        const auto pr = prog (scale, rnd);
        const int root = 33 + ((key - 9 + 12) % 12);
        juce::Array<juce::var> notes;
        for (size_t i = 0; i < pr.size(); ++i)
        {
            const int r = root + model::triad (scale, pr[i])[0];
            const double s = static_cast<double> (i) * 8;
            notes.add (note (r, s, 3, .9));
            notes.add (note (r, s + 3, 1, .6));
            notes.add (note (r + 12, s + 6, 2, .7));
        }
        acts.add (obj ({ { "do", "newPattern" }, { "name", "Bass " + NN[static_cast<size_t> (key)] }, { "length", 32 } }));
        acts.add (obj ({ { "do", "notes" }, { "channel", "bass" }, { "notes", notes } }));
        acts.add (obj ({ { "do", "mode" }, { "value", "pattern" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "roll" } }));
        return { "A bouncy " + keyName + " bass line over two bars in a new pattern, with an octave jump at the end of each chord. Press Space to hear it.", acts };
    }
    if (make && has (t, L"melod|lead|hook|tune|riff"))
    {
        const auto* s7 = model::scaleSteps (scale);
        const auto& sc = s7 != nullptr && s7->size() == 7 ? *s7 : *model::scaleSteps ("minor");
        static const std::vector<std::vector<int>> rhythms { { 0, 2, 3, 6, 8, 10, 12 }, { 0, 3, 6, 8, 11, 12, 14 }, { 0, 2, 4, 6, 7, 10, 12, 14 }, { 0, 1, 4, 6, 8, 9, 12 } };
        const auto& rhythm = pick (rhythms, rnd);
        int deg = pick (std::vector<int> { 0, 2, 4 }, rnd);
        const int root = 60 + key;
        juce::Array<juce::var> notes;
        for (size_t i = 0; i < rhythm.size(); ++i)
        {
            if (i > 0)
            {
                const int st = pick (std::vector<int> { -2, -1, -1, 1, 1, 2, 0, 3, -3 }, rnd);
                int nd = deg + st;
                if (nd < 0 || nd > 9)
                    nd = deg - st;
                deg = juce::jlimit (0, 9, nd);
            }
            if (i == rhythm.size() - 1)
                deg = pick (std::vector<int> { 0, 2, 4, 7 }, rnd);
            const int next = i + 1 < rhythm.size() ? rhythm[i + 1] : 16;
            const int s = rhythm[i];
            notes.add (note (root + sc[static_cast<size_t> (deg % 7)] + 12 * (deg / 7), s, std::max (1, std::min (next - s, 4)),
                             std::round ((.7 + rnd.nextDouble() * .25) * 100) / 100));
        }
        acts.add (obj ({ { "do", "newPattern" }, { "name", "Melody idea" } }));
        acts.add (obj ({ { "do", "notes" }, { "channel", "lead" }, { "notes", notes } }));
        acts.add (obj ({ { "do", "scale" }, { "key", NN[static_cast<size_t> (key)] }, { "scale", scale } }));
        acts.add (obj ({ { "do", "mode" }, { "value", "pattern" } }));
        acts.add (obj ({ { "do", "open" }, { "window", "roll" } }));
        return { "A short " + keyName + " melody idea in a new pattern. It's random within the scale, so ask again for another take, then keep the bits you like.", acts };
    }
    const std::wstring w (t.toWideCharPointer());
    for (auto& n : nav())
        if (std::regex_search (w, n.re))
            return { n.say, { obj ({ { "do", "guide" }, { "steps", n.steps } }) } };
    return { juce::String ("I'm the built-in helper, since no AI provider is set up (Settings, Assistant), so my vocabulary is small. Try ")
                 + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x9cwhere is the mixer?\xe2\x80\x9d, \xe2\x80\x9cshow me around\xe2\x80\x9d, \xe2\x80\x9cmake a house beat\xe2\x80\x9d, "
                                                         "\xe2\x80\x9c" "chords in D minor\xe2\x80\x9d, \xe2\x80\x9cwrite a bass line\xe2\x80\x9d or \xe2\x80\x9cgive me a melody\xe2\x80\x9d.")),
             {} };
}
} // namespace

LocalReply local (const juce::String& q, const juce::var& S, juce::Random& rnd)
{
    auto r = localCore (q, S, rnd);
    if (researchCue (q))
        r.say = "Researching artists and songs needs an AI provider (Settings, Assistant), so here's a generic take. " + r.say;
    return r;
}
} // namespace bb::assistant
