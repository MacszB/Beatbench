#include "model/FreePlugins.h"

#include "model/JsValue.h"

#include <BinaryData.h>

#include <algorithm>
#include <regex>

namespace bb::model
{
namespace
{
juce::StringArray strings (const juce::var& v)
{
    juce::StringArray out;
    if (auto* a = v.getArray())
        for (auto& x : *a)
            out.add (x.toString());
    return out;
}
juce::String plain (const juce::String& s) { return s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); }
} // namespace

juce::String FreePlugin::accountText() const
{
    return account == "none" ? "No sign-up" : account == "email" ? "Free, asks for an email" : account == "manager" ? "Free account and its maker's install program"
         : account == "ilok" ? "Free account and a free iLok account" : "Free account needed";
}

bool FreePlugin::isCalled (const juce::String& hostName, const juce::String& vendor) const
{
    const auto n = plain (hostName);
    if (n.isEmpty())
        return false;
    // a name anyone could have used ("Compressor") only counts with its maker's name
    static const juce::StringArray common { "compressor", "limiter", "reverb", "delay", "gate", "chorus", "phaser", "flanger", "distortion", "gain", "stereo", "eq", "equalizer",
                                            "ensemble", "resonator", "shaper", "bitcrush", "bitcrusher", "dynamics", "haas", "piano", "organ", "plasma", "emergence", "fire", "drift",
                                            "transient", "wavetable", "loudness", "oscilloscope", "vu", "prefix", "reverie", "fracture", "helm", "vital" };
    const auto v = plain (vendor), m = plain (maker);
    const bool sameMaker = v.isNotEmpty() && m.isNotEmpty() && (v.contains (m) || m.contains (v) || v.startsWith (m.substring (0, 5)));
    auto names = match;
    names.add (name);
    for (auto& x : names)
        if (plain (x) == n)
            return ! common.contains (n) || sameMaker || v.isEmpty();
    return false;
}

const FreePlugins& FreePlugins::builtIn()
{
    static const FreePlugins library = []
    {
        FreePlugins f;
        juce::var root;
        if (js::parseJson (juce::String::fromUTF8 (BinaryData::plugins_json, BinaryData::plugins_jsonSize), root).failed())
            return f;
        if (auto* a = js::get (root, "plugins").getArray())
            for (auto& p : *a)
            {
                FreePlugin x;
                const auto str = [&p] (const char* k) { const auto v = js::get (p, k); return v.isString() ? v.toString() : juce::String(); };
                x.id = str ("id"), x.name = str ("name"), x.maker = str ("maker"), x.kind = str ("kind"), x.what = str ("what"), x.page = str ("page");
                x.license = str ("license"), x.note = str ("note"), x.account = str ("account");
                x.uses = strings (js::get (p, "uses")), x.genres = strings (js::get (p, "genres")), x.match = strings (js::get (p, "match"));
                x.instrument = js::truthy (js::get (p, "instrument"));
                if (const auto d = js::get (p, "direct"); d.isObject())
                {
                    x.url = js::get (d, "url").toString(), x.sha256 = js::get (d, "sha256").toString(), x.version = js::get (d, "version").toString();
                    x.bytes = static_cast<juce::int64> (js::toNumber (js::get (d, "bytes")));
                }
                f.plugins.push_back (std::move (x));
            }
        if (auto* a = js::get (root, "sets").getArray())
            for (auto& s : *a)
            {
                PluginSet g { js::get (s, "id").toString(), js::get (s, "title").toString(), js::get (s, "genre").toString(), js::get (s, "what").toString(), {} };
                if (auto* ps = js::get (s, "picks").getArray())
                    for (auto& p : *ps)
                        g.picks.push_back ({ js::get (p, "id").toString(), js::get (p, "why").toString() });
                f.groups.push_back (std::move (g));
            }
        for (const char* k : { "synth", "sampler", "drums", "keys", "bass", "guitar", "orchestral", "ethnic", "texture", "eq", "compressor", "limiter", "reverb", "delay", "modulation", "distortion", "lofi",
                               "vocal", "pitch", "filter", "stereo", "transient", "sidechain", "multi", "meter", "utility" })
            if (std::any_of (f.plugins.begin(), f.plugins.end(), [k] (auto& p) { return p.kind == k; }))
                f.kindNames.add (k);
        return f;
    }();
    return library;
}

const FreePlugin* FreePlugins::find (const juce::String& id) const
{
    const auto it = std::find_if (plugins.begin(), plugins.end(), [&id] (auto& p) { return p.id == id; });
    return it == plugins.end() ? nullptr : &*it;
}

const PluginSet* FreePlugins::set (const juce::String& id) const
{
    const auto it = std::find_if (groups.begin(), groups.end(), [&id] (auto& s) { return s.id == id; });
    return it == groups.end() ? nullptr : &*it;
}

const PluginSet* FreePlugins::setIn (const juce::String& sentence) const
{
    // (the narrower names first: "drum and bass" before "bass", "lofi hip hop" is lofi)
    static const std::vector<std::pair<std::wregex, juce::String>> names = []
    {
        std::vector<std::pair<std::wregex, juce::String>> v;
        const std::pair<const wchar_t*, const char*> list[] {
            { L"\\b(lo.?fi|chill.?hop|study beats?)\\b", "lofi" }, { L"\\bdrill\\b", "drill" }, { L"\\bphonk\\b", "phonk" }, { L"\\b(hyper.?pop|digicore|glitch.?core|pc music)\\b", "hyperpop" },
            { L"\\b(drum (and|&|n|'?n'?) ?bass|d ?(&|n|and) ?b|dnb|jungle|liquid|neuro(funk)?)\\b", "dnb" }, { L"\\b(uk ?g|garage|2.?step)\\b", "uk garage" }, { L"\\b(dub.?step|riddim|brostep)\\b", "dubstep" },
            { L"\\bjersey\\b", "jersey club" }, { L"\\bamapiano\\b", "amapiano" }, { L"\\bafro\\w*", "afro" }, { L"\\b(reggaeton|dembow|perreo)\\b", "reggaeton" }, { L"\\b(reggae|dub|dancehall)\\b", "reggae" },
            { L"\\b(synth.?wave|retro.?wave|outrun|80'?s|eighties)\\b", "synthwave" }, { L"\\b(trap|rage|plugg)\\b", "trap" }, { L"\\b(hip.?hop|boom.?bap|rap)\\b", "hip hop" },
            { L"\\b(r ?(&|n|and) ?b|rnb|neo.?soul|soul)\\b", "rnb" }, { L"\\btechno\\b", "techno" }, { L"\\btrance\\b", "trance" }, { L"\\b(house|edm)\\b", "house" }, { L"\\bdisco\\b", "disco" }, { L"\\bfunky?\\b", "funk" },
            { L"\\bbossa\\b", "bossa nova" }, { L"\\bjazzy?\\b", "jazz" }, { L"\\bmetal(core)?\\b", "metal" }, { L"\\b(rock|punk|grunge|indie)\\b", "rock" }, { L"\\b(country|folk)\\b", "country" },
            { L"\\b(cinematic|orchestral?|film|movie|trailer|scores?)\\b", "cinematic" }, { L"\\b(ambient|drone|meditation)\\b", "ambient" }, { L"\\bpop\\b", "pop" },
            { L"\\b(ethereal|dreamy|the video|like the video)\\b", "video" }, { L"\\b(vocals?|voices?|singing|vocal chops?)\\b", "vocals" },
            { L"\\b(mix(ing|es)?|master(ing)?|basics?|essentials?|must.?have|start(er|ing)?|beginners?|every song)\\b", "start" }
        };
        for (auto& [re, id] : list)
            v.emplace_back (std::wregex (re, std::regex::icase), id);
        return v;
    }();
    const std::wstring s = sentence.toWideCharPointer();
    for (auto& [re, id] : names)
        if (std::regex_search (s, re))
            return set (id);
    return nullptr;
}

std::vector<const FreePlugin*> FreePlugins::search (const juce::String& query, const juce::String& kind, const juce::String& genre) const
{
    auto words = juce::StringArray::fromTokens (query.toLowerCase(), " ,", "");
    words.removeEmptyStrings();
    std::vector<std::pair<int, const FreePlugin*>> found;
    for (auto& p : plugins)
    {
        if ((kind.isNotEmpty() && p.kind != kind) || (genre.isNotEmpty() && ! p.genres.contains (genre) && ! p.genres.contains ("all")))
            continue;
        const auto name = p.name.toLowerCase(), maker = p.maker.toLowerCase();
        const auto sort = p.kind + " " + kindTitle (p.kind).toLowerCase() + " " + p.uses.joinIntoString (" ").toLowerCase() + " " + p.genres.joinIntoString (" ");
        const auto rest = p.what.toLowerCase() + " " + p.note.toLowerCase() + " " + p.id;
        int score = 0;
        bool all = true;
        for (auto& w : words)
        {
            const int s = name.startsWith (w) ? 8 : name.contains (w) ? 6 : maker.contains (w) ? 4 : sort.contains (w) ? 3 : rest.contains (w) ? 1 : 0;
            all = all && s > 0;
            score += s;
        }
        if (all)
            found.emplace_back (score, &p);
    }
    std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    std::vector<const FreePlugin*> out;
    for (auto& [s, p] : found)
        out.push_back (p);
    return out;
}

juce::String FreePlugins::kindTitle (const juce::String& k)
{
    static const std::pair<const char*, const char*> titles[] { { "eq", "EQ" }, { "lofi", "Lo-fi" }, { "ethnic", "World" }, { "multi", "Creative" }, { "meter", "Meter" }, { "vocal", "Vocal" }, { "pitch", "Pitch and tuning" },
                                                                { "sidechain", "Sidechain and gate" }, { "transient", "Transients" }, { "stereo", "Stereo width" }, { "texture", "Pads and textures" } };
    for (auto& [a, b] : titles)
        if (k == a)
            return b;
    return k.substring (0, 1).toUpperCase() + k.substring (1);
}
} // namespace bb::model
