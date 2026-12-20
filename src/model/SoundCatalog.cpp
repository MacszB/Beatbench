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
} // namespace bb::model
