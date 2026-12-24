#include "model/SoundCatalog.h"

#include "model/JsValue.h"

#include <BinaryData.h>

namespace bb::model
{
juce::Result SoundCatalog::fromJson (const juce::String& text, SoundCatalog& result)
{
    SoundCatalog catalog;
    if (auto r = catalog.add (text); r.failed())
        return r;
    result = std::move (catalog);
    return juce::Result::ok();
}

juce::Result SoundCatalog::add (const juce::String& text)
{
    juce::var root;
    if (auto parsed = js::parseJson (text, root); parsed.failed())
        return parsed;
    const auto list = js::get (root, "sounds");
    if (! list.isArray())
        return juce::Result::fail ("sounds.json has no \"sounds\" array");

    if (auto* cs = js::get (root, "categories").getArray())
        for (auto& c : *cs)
            cats.push_back ({ js::get (c, "name").toString(), js::get (c, "color").toString(), js::get (c, "kind").toString(), js::get (c, "noun").toString() });
    for (auto& s : *list.getArray())
    {
        SoundInfo info;
        info.id = js::get (s, "id").toString();
        if (info.id.isEmpty())
            return juce::Result::fail ("A sound without an id");
        info.name = js::get (s, "name").toString();
        info.cat = js::get (s, "cat").toString();
        info.kind = js::get (s, "kind").toString();
        info.color = js::get (s, "color").toString();
        info.desc = js::get (s, "desc").toString();
        info.tags = js::get (s, "tags").toString();
        if (js::has (s, "eng")) info.engine = js::get (s, "eng").toString();
        info.params = js::get (s, "p");
        info.def = js::has (s, "def") ? js::get (s, "def") : juce::var::undefined();
        if (js::has (s, "root")) info.root = static_cast<int> (js::toNumber (s, "root"));
        if (js::has (s, "g")) info.gain = js::toNumber (s, "g");
        if (js::has (s, "ord")) info.order = static_cast<int> (js::toNumber (s, "ord"));
        if (byId.count (info.id) != 0)
            return juce::Result::fail ("Sound id listed twice: " + info.id);
        byId[info.id] = sounds.size();
        sounds.push_back (std::move (info));
    }
    return juce::Result::ok();
}

const SoundCatalog& SoundCatalog::builtIn()
{
    static const SoundCatalog catalog = []
    {
        SoundCatalog c;
        for (auto [text, size] : { std::pair { BinaryData::sounds_json, BinaryData::sounds_jsonSize }, std::pair { BinaryData::instruments_json, BinaryData::instruments_jsonSize }, std::pair { BinaryData::vocals_json, BinaryData::vocals_jsonSize } })
        {
            const auto result = c.add (juce::String::fromUTF8 (text, size));
            jassert (result.wasOk()); // both files are generated and tested
            juce::ignoreUnused (result);
        }
        return c;
    }();
    return catalog;
}

const SoundInfo* SoundCatalog::find (const juce::String& id) const
{
    const auto it = byId.find (id);
    return it == byId.end() ? nullptr : &sounds[it->second];
}
std::vector<const SoundInfo*> SoundCatalog::inCategory (const juce::String& cat, SoundNature nature) const
{
    std::vector<const SoundInfo*> out;
    for (auto& s : sounds)
        if (s.cat == cat && fits (s, nature))
            out.push_back (&s);
    std::stable_sort (out.begin(), out.end(), [] (const SoundInfo* a, const SoundInfo* b) { return a->order < b->order; });
    return out;
}

juce::String SoundCatalog::norm (const juce::String& s)
{
    juce::String out;
    for (auto c : s.toLowerCase())
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            out += juce::String::charToString (c);
    return out;
}

juce::String SoundCatalog::shortName (const juce::String& id) const
{
    const auto* s = find (id);
    if (s == nullptr)
        return {};
    for (auto& c : cats)
        if (c.name == s->cat && c.noun.isNotEmpty() && s->name.endsWith (" " + c.noun))
            return s->name.dropLastCharacters (c.noun.length() + 1);
    return s->name;
}

namespace
{
// sounds.js tok: lower-case words (hi-hat -> hat, lo-fi -> lofi), a plural s dropped from longer words
juce::StringArray tok (const juce::String& raw)
{
    auto s = raw.toLowerCase();
    for (auto [a, b] : { std::pair<const char*, const char*> { "hi-hat", "hat" }, { "hi hat", "hat" }, { "hihat", "hat" }, { "lo-fi", "lofi" }, { "lo fi", "lofi" } })
        s = s.replace (a, b);
    juce::StringArray out;
    juce::String w;
    const auto flush = [&]
    {
        if (w.isEmpty())
            return;
        if (w.length() > 3 && w.endsWithChar ('s') && ! w.endsWith ("ss"))
            w = w.dropLastCharacters (1);
        out.add (w);
        w = {};
    };
    for (auto c : s)
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            w += juce::String::charToString (c);
        else
            flush();
    }
    flush();
    return out;
}
const std::map<juce::String, juce::String>& csyn()
{
    static const std::map<juce::String, juce::String> m {
        { "kick", "Kicks" }, { "bd", "Kicks" }, { "808", "808s" }, { "snare", "Snares" }, { "sd", "Snares" }, { "clap", "Claps" }, { "rim", "Rims & Snaps" },
        { "snap", "Rims & Snaps" }, { "stick", "Rims & Snaps" }, { "hat", "Hats" }, { "hh", "Hats" }, { "closed", "Hats" }, { "open", "Open Hats" },
        { "cymbal", "Cymbals" }, { "crash", "Cymbals" }, { "ride", "Cymbals" }, { "tom", "Toms" }, { "perc", "Percussion" }, { "percussion", "Percussion" },
        { "bass", "Bass" }, { "sub", "Bass" }, { "lead", "Leads" }, { "synth", "Leads" }, { "pad", "Pads" }, { "key", "Keys" }, { "piano", "Keys" }, { "ep", "Keys" },
        { "organ", "Keys" }, { "rhode", "Keys" }, { "wurli", "Keys" }, { "pluck", "Plucks" }, { "guitar", "Plucks" }, { "bell", "Mallets & Bells" },
        { "mallet", "Mallets & Bells" }, { "marimba", "Mallets & Bells" }, { "vibe", "Mallets & Bells" }, { "string", "Strings & Brass" },
        { "violin", "Strings & Brass" }, { "cello", "Strings & Brass" }, { "brass", "Strings & Brass" }, { "horn", "Strings & Brass" },
        { "trumpet", "Strings & Brass" }, { "flute", "Strings & Brass" }, { "chord", "Chords & Stabs" }, { "stab", "Chords & Stabs" }, { "vox", "Vox" },
        { "vocal", "Vox" }, { "voice", "Vox" }, { "choir", "Vox" }, { "fx", "FX" }, { "sfx", "FX" }, { "riser", "FX" }, { "impact", "FX" }, { "effect", "FX" },
        { "transition", "FX" }, { "sweep", "FX" } };
    return m;
}
bool someStartsWith (const juce::StringArray& set, const juce::String& w)
{
    for (auto& x : set)
        if (x.startsWith (w))
            return true;
    return false;
}
} // namespace

std::vector<const SoundInfo*> SoundCatalog::search (const juce::String& query, size_t limit, SoundNature nature) const
{
    auto raw = query.trim();
    juce::String hint;
    // "Category: words"
    if (const int colon = raw.indexOfChar (':'); colon >= 2 && colon <= 30)
    {
        const auto head = raw.substring (0, colon), rest = raw.substring (colon + 1).trimStart();
        // catOf: a category by its name (or the start of it), or by a synonym of its first word
        const auto n = norm (head);
        for (auto& c : cats)
            if (norm (c.name) == n || (norm (c.name).startsWith (n) && n.length() > 2))
            {
                hint = c.name;
                break;
            }
        if (hint.isEmpty())
            if (const auto t = tok (head); ! t.isEmpty())
                if (auto it = csyn().find (t[0]); it != csyn().end())
                    hint = it->second;
        raw = rest.isNotEmpty() ? rest : head;
    }
    const auto qs = tok (raw);
    const auto qn = norm (raw);
    if (qs.isEmpty() && hint.isEmpty())
        return {};
    std::map<juce::String, int> catIndex;
    for (size_t k = 0; k < cats.size(); ++k)
        catIndex[cats[k].name] = static_cast<int> (k);
    struct Hit { int score, cat, ord; const SoundInfo* s; };
    std::vector<Hit> out;
    for (auto& s : sounds)
    {
        if ((hint.isNotEmpty() && s.cat != hint) || ! fits (s, nature))
            continue;
        const auto n = tok (s.name), t = tok (s.tags + " " + s.desc), c = tok (s.cat);
        const auto nn = norm (s.name), sn = norm (shortName (s.id));
        int sc = 0, hits = 0;
        if (s.id == raw.toLowerCase() || nn == qn || (hint.isNotEmpty() && sn == qn))
            sc += 100;
        else if (qn.length() > 2 && nn.startsWith (qn))
            sc += 12;
        else if (qn.length() > 2 && nn.contains (qn))
            sc += 6;
        for (auto& w : qs)
        {
            int h = n.contains (w) ? 10 : (w.length() > 2 && someStartsWith (n, w)) ? 6 : 0;
            if (auto it = csyn().find (w); it != csyn().end() && it->second == s.cat)
                h = std::max (h, 8) + 8;
            else if (c.contains (w))
                h = std::max (h, 8);
            if (h == 0)
                h = t.contains (w) ? 4 : (w.length() > 3 && someStartsWith (t, w)) ? 2 : 0;
            if (h != 0)
            {
                ++hits;
                sc += h;
            }
        }
        if (hint.isNotEmpty() && qs.isEmpty())
            sc = 1;
        if (sc > 0)
            out.push_back ({ sc + hits * 5, catIndex[s.cat], s.order, &s });
    }
    if (out.empty() && hint.isNotEmpty())
        return search (raw, limit, nature);
    std::stable_sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b)
    {
        if (a.score != b.score)
            return a.score > b.score;
        if (a.cat != b.cat)
            return a.cat < b.cat;
        return a.ord < b.ord;
    });
    std::vector<const SoundInfo*> r;
    for (auto& h : out)
        if (r.size() < limit)
            r.push_back (h.s);
    return r;
}

const std::vector<SoundCatalog::Groove>& SoundCatalog::builtInGrooves()
{
    static const std::vector<Groove> grooves = []
    {
        std::vector<Groove> g;
        juce::var root;
        if (js::parseJson (juce::String::fromUTF8 (BinaryData::grooves_json, BinaryData::grooves_jsonSize), root).wasOk())
            if (auto* list = js::get (root, "grooves").getArray())
                for (auto& x : *list)
                {
                    Groove gr { js::get (x, "name").toString(), js::get (x, "tag").toString(), js::toNumber (x, "bpm"), js::toNumber (x, "swing"), {} };
                    if (auto* parts = js::get (x, "parts").getDynamicObject())
                        for (auto& p : parts->getProperties())
                            gr.parts.emplace_back (p.name.toString(), p.value.toString());
                    g.push_back (std::move (gr));
                }
        return g;
    }();
    return grooves;
}
} // namespace bb::model
