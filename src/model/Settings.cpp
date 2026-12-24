#include "model/Settings.h"

#include "platform/SaveLater.h"
#include "model/JsValue.h"

#include <BinaryData.h>

#include <cmath>

namespace bb::model
{
Settings::Settings (juce::File f) : file (std::move (f))
{
    juce::var root;
    js::parseJson (juce::String::fromUTF8 (BinaryData::settings_json, BinaryData::settings_jsonSize), root);
    if (auto* d = js::get (root, "defaults").getDynamicObject())
        defaults = d->getProperties();
    // the ones the web app keeps in B.L (settings.js getV)
    defaults.set ("research", "auto");
    defaults.set ("follow", true);
    defaults.set ("smpSnap", true);
    defaults.set ("smpHear", true); // native: the sampler plays the sample after each change
    defaults.set ("lesson", juce::String()); // native: the tutorial's genre and step ("house:4"), to go on later
    defaults.set ("vocMic", "");
    defaults.set ("vocLiveNS", false);
    defaults.set ("updates", false); // native: nothing is asked of the internet until the user says so

    if (auto* a = js::get (root, "sections").getArray())
        for (auto& s : *a)
            secs.push_back ({ js::get (s, "id").toString(), js::get (s, "name").toString() });
    if (auto* a = js::get (root, "accents").getArray())
        for (auto& s : *a)
            accentList.push_back ({ js::get (s, "id").toString(), js::get (s, "name").toString(), js::get (s, "color").toString() });
    if (auto* a = js::get (root, "items").getArray())
        for (auto& s : *a)
        {
            Item it;
            it.sec = js::get (s, "sec").toString();
            it.key = js::get (s, "k").toString();
            it.label = js::get (s, "label").toString();
            it.help = js::get (s, "help").toString();
            it.type = js::get (s, "type").toString();
            it.text = js::get (s, "text").toString();
            it.test = js::truthy (js::get (s, "test"));
            if (auto* o = js::get (s, "opts").getArray())
                for (auto& opt : *o)
                    it.opts.add ({ opt[0], opt[1].toString() });
            if (js::has (s, "min"))
            {
                it.min = js::toNumber (s, "min");
                it.max = js::toNumber (s, "max");
                it.step = js::toNumber (s, "step");
            }
            all.push_back (std::move (it));
        }
    {
        Item it;
        it.sec = "about";
        it.key = "updates";
        it.label = "Look for updates when Beatbench starts";
        it.help = "Asks GitHub for the newest version's number and tells you when there is one. Nothing about you or your music is sent.";
        it.type = "toggle";
        all.push_back (std::move (it));
    }
    if (auto* a = js::get (root, "shortcuts").getArray())
        for (auto& g : *a)
        {
            ShortcutGroup grp { js::get (g, "group").toString(), {} };
            if (auto* list = js::get (g, "keys").getArray())
                for (auto& k : *list)
                {
                    Shortcut sc;
                    if (auto* ks = js::get (k, "keys").getArray())
                        for (auto& x : *ks)
                            sc.keys.add (x.toString());
                    sc.what = js::get (k, "what").toString();
                    grp.list.push_back (sc);
                }
            keys.push_back (std::move (grp));
        }

    platform::finishSaves();
    if (file.existsAsFile())
        if (auto saved = juce::JSON::parse (file); auto* o = saved.getDynamicObject())
            for (auto& p : o->getProperties())
                if (defaults.contains (p.name))
                    values.set (p.name, p.value);
}

juce::var Settings::get (const juce::String& key) const
{
    const juce::Identifier id (key);
    if (values.contains (id))
        return values[id];
    return defaults[id];
}

void Settings::set (const juce::String& key, const juce::var& value)
{
    if (const auto* v = values.getVarPointer (key); v != nullptr && *v == value)
        return; // unchanged: no write to disk (some callers set the same value many times a second)
    values.set (key, value);
    save();
    if (onChange)
        onChange (key);
}

void Settings::resetAll()
{
    values.clear();
    save();
    if (onChange)
        onChange ("*");
}

void Settings::save() const
{
    if (file == juce::File())
        return;
    auto* o = new juce::DynamicObject();
    for (auto& p : values)
        o->setProperty (p.name, p.value);
    file.getParentDirectory().createDirectory();
    platform::saveLater (file, juce::JSON::toString (juce::var (o)));
}

juce::String Settings::accentColour() const
{
    const auto id = get ("accent").toString();
    for (auto& a : accentList)
        if (a.id == id)
            return a.color;
    return accentList.empty() ? juce::String ("#5fd6bd") : accentList.front().color;
}

juce::String Settings::format (const Item& item, const juce::var& value)
{
    const double v = value;
    if (item.key == "metroVol") return juce::String (static_cast<int> (std::round (v * 100))) + "%"; // pct
    if (item.key == "recOffset") return v == 0 ? juce::String ("Automatic") : (v > 0 ? "+" : "") + juce::String (static_cast<int> (v)) + " ms";
    if (item.key == "newBpm") return juce::String (static_cast<int> (v)) + " BPM";
    return juce::String (v);
}
} // namespace bb::model
