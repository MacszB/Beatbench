#include "model/SoundCatalog.h"

#include "model/JsValue.h"

#include <BinaryData.h>

namespace bb::model
{
juce::Result SoundCatalog::fromJson (const juce::String& text, SoundCatalog& result)
{
    juce::var root;
    if (auto parsed = js::parseJson (text, root); parsed.failed())
        return parsed;
    const auto list = js::get (root, "sounds");
    if (! list.isArray())
        return juce::Result::fail ("sounds.json has no \"sounds\" array");

    SoundCatalog catalog;
    if (auto* cs = js::get (root, "categories").getArray())
        for (auto& c : *cs)
            catalog.cats.push_back ({ js::get (c, "name").toString(), js::get (c, "color").toString(), js::get (c, "kind").toString() });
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
        if (catalog.byId.count (info.id) != 0)
            return juce::Result::fail ("Sound id listed twice: " + info.id);
        catalog.byId[info.id] = catalog.sounds.size();
        catalog.sounds.push_back (std::move (info));
    }
    result = std::move (catalog);
    return juce::Result::ok();
}

const SoundCatalog& SoundCatalog::builtIn()
{
    static const SoundCatalog catalog = []
    {
        SoundCatalog c;
        const auto result = fromJson (juce::String::fromUTF8 (BinaryData::sounds_json, BinaryData::sounds_jsonSize), c);
        jassert (result.wasOk()); // data/sounds.json is generated and tested
        juce::ignoreUnused (result);
        return c;
    }();
    return catalog;
}

const SoundInfo* SoundCatalog::find (const juce::String& id) const
{
    const auto it = byId.find (id);
    return it == byId.end() ? nullptr : &sounds[it->second];
}
std::vector<const SoundInfo*> SoundCatalog::inCategory (const juce::String& cat) const
{
    std::vector<const SoundInfo*> out;
    for (auto& s : sounds)
        if (s.cat == cat)
            out.push_back (&s);
    std::stable_sort (out.begin(), out.end(), [] (const SoundInfo* a, const SoundInfo* b) { return a->order < b->order; });
    return out;
}

std::vector<const SoundInfo*> SoundCatalog::search (const juce::String& query, size_t limit) const
{
    const auto words = juce::StringArray::fromTokens (query.toLowerCase(), " ", "");
    const auto q = query.trim().toLowerCase();
    std::vector<std::pair<int, const SoundInfo*>> hits;
    for (auto& s : sounds)
    {
        const auto hay = (s.name + " " + s.cat + " " + s.tags + " " + s.desc + " " + s.id).toLowerCase();
        bool all = true;
        for (auto& w : words)
            all = all && (w.isEmpty() || hay.contains (w));
        if (all)
            hits.push_back ({ s.name.toLowerCase().startsWith (q) ? 0 : s.name.toLowerCase().contains (q) ? 1 : 2, &s });
    }
    std::stable_sort (hits.begin(), hits.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    std::vector<const SoundInfo*> out;
    for (auto& [rank, s] : hits)
        if (out.size() < limit)
            out.push_back (s);
    return out;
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
