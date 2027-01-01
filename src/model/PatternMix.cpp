#include "model/PatternMix.h"

#include "model/Project.h"

namespace bb::model
{
namespace
{
juce::var ownMix (const juce::var& pattern, const juce::String& channel)
{
    const auto m = js::get (js::get (pattern, "mix"), channel);
    return m.isObject() ? m : juce::var();
}
juce::var shallow (const juce::var& o)
{
    auto out = js::object();
    if (auto* d = o.getDynamicObject())
        for (auto& p : d->getProperties())
            js::set (out, p.name, p.value);
    return out;
}
} // namespace

const juce::StringArray& mixKeys()
{
    static const juce::StringArray k { "vol", "pan", "rev", "dly", "eq", "drv", "wid", "tone", "duck", "fx" };
    return k;
}
bool isMixKey (const juce::String& key) { return mixKeys().contains (key); }
juce::String channelOfStrip (const juce::String& strip) { return strip.upToFirstOccurrenceOf ("@", false, false); }

bool canOwnMix (const juce::var& ch)
{
    const auto type = js::get (ch, "type").toString();
    return ch.isObject() && type != "vocal" && type != "audio";
}

juce::String stripIn (const juce::var&, const juce::String& channel, const juce::var& pattern)
{
    return ownMix (pattern, channel).isObject() ? channel + "@" + js::get (pattern, "id").toString() : channel;
}
juce::String stripIn (const juce::var& S, const juce::String& channel) { return stripIn (S, channel, curPat (S)); }

juce::var mixOf (const juce::var& S, const juce::String& strip)
{
    if (strip == "master")
        return S;
    if (const auto c = chan (S, strip); c.isObject())
        return c;
    if (! strip.contains ("@"))
        return {};
    return ownMix (pat (S, strip.fromFirstOccurrenceOf ("@", false, false)), channelOfStrip (strip));
}

juce::String stripName (const juce::var& S, const juce::String& strip)
{
    if (strip == "master" || strip == "g")
        return "Master";
    const auto name = js::get (chan (S, channelOfStrip (strip)), "name").toString();
    if (! strip.contains ("@"))
        return name;
    return name + " in " + js::get (pat (S, strip.fromFirstOccurrenceOf ("@", false, false)), "name").toString();
}

std::vector<MixStrip> mixStrips (const juce::var& S)
{
    std::vector<MixStrip> out;
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            out.push_back ({ js::get (c, "id").toString(), c, c });
    if (js::truthy (js::get (S, "forEngine")))
        return out; // (they are channels there)
    if (const auto* pats = js::get (S, "patterns").getArray())
        for (auto& p : *pats)
            if (auto* own = js::get (p, "mix").getDynamicObject())
                for (auto& m : own->getProperties())
                    if (const auto c = chan (S, m.name.toString()); canOwnMix (c) && m.value.isObject())
                        out.push_back ({ m.name.toString() + "@" + js::get (p, "id").toString(), c, m.value });
    return out;
}

void setOwnMix (juce::var& S, const juce::String& channel, const juce::String& pattern, bool own)
{
    auto p = pat (S, pattern);
    const auto c = chan (S, channel);
    if (! p.isObject() || ! canOwnMix (c))
        return;
    if (! own)
    {
        if (js::get (p, "mix").isObject())
            js::remove (js::get (p, "mix"), channel);
        return;
    }
    if (ownMix (p, channel).isObject())
        return;
    auto m = js::object();
    for (auto& k : mixKeys())
        if (js::has (c, k))
            js::set (m, k, js::deepCopy (js::get (c, k)));
    if (auto* slots = js::get (m, "fx").getArray())
        for (auto& s : *slots)
        {
            // the same plug-ins as they are set now, and from here on their own
            js::set (s, "uid", juce::Uuid().toString().substring (0, 8));
            js::remove (s, "group");
            js::remove (s, "linked");
        }
    if (! js::get (p, "mix").isObject())
        js::set (p, "mix", js::object());
    js::set (js::get (p, "mix"), channel, m);
}

juce::var copyKeepingNotes (const juce::var& S, const juce::var& before)
{
    const auto now = js::get (S, "patterns"), was = js::get (before, "patterns");
    if (! now.isArray() || ! was.isArray() || now.size() != was.size())
        return js::deepCopy (S);
    for (int i = 0; i < now.size(); ++i)
        if (js::get (now[i], "id") != js::get (was[i], "id"))
            return js::deepCopy (S);
    auto out = js::object();
    for (auto& p : S.getDynamicObject()->getProperties())
        if (p.name != juce::Identifier ("patterns"))
            js::set (out, p.name.toString(), js::deepCopy (p.value));
    juce::Array<juce::var> patterns;
    for (int i = 0; i < now.size(); ++i)
    {
        auto one = js::object(); // (its own mix may have moved)
        for (auto& p : now[i].getDynamicObject()->getProperties())
            js::set (one, p.name.toString(), p.name == juce::Identifier ("data") ? js::get (was[i], "data") : js::deepCopy (p.value));
        patterns.add (one);
    }
    js::set (out, "patterns", patterns);
    return out;
}

juce::var forEngine (const juce::var& S)
{
    if (js::truthy (js::get (S, "forEngine")))
        return S;
    const auto all = mixStrips (S);
    const auto* chans = js::get (S, "channels").getArray();
    if (chans == nullptr || all.size() == static_cast<size_t> (chans->size()))
        return S;
    auto out = js::deepCopy (S);
    js::set (out, "forEngine", true);
    auto& list = *js::get (out, "channels").getArray();
    juce::Array<juce::var> lanes, triggers;
    const auto trig = js::get (js::get (out, "asc"), "trig");
    for (size_t i = static_cast<size_t> (chans->size()); i < all.size(); ++i)
    {
        const auto& strip = all[i];
        const auto from = channelOfStrip (strip.id);
        const auto channel = chan (out, from);
        const auto mix = mixOf (out, strip.id);
        auto c = shallow (channel);
        for (auto& k : mixKeys())
        {
            js::remove (c, k);
            if (js::has (mix, k))
                js::set (c, k, js::get (mix, k));
        }
        js::set (c, "id", strip.id);
        js::set (c, "place", list.indexOf (channel)); // (a loose groove plays it as the channel it is)
        // its notes in that pattern
        auto data = js::get (pat (out, strip.id.fromFirstOccurrenceOf ("@", false, false)), "data");
        if (js::has (data, from))
        {
            js::set (data, strip.id, js::get (data, from));
            js::remove (data, from);
        }
        // the channel's automation moves this one too; a trigger is one here as well
        if (const auto* autos = js::get (out, "autos").getArray())
            for (auto& a : *autos)
                if (js::get (a, "ch").toString() == from)
                {
                    const auto k = js::get (a, "k").toString();
                    if (k.startsWith ("plug:") && ! k.startsWith ("plug:inst:"))
                        continue; // (an effect of the shared mix)
                    auto lane = shallow (a);
                    js::set (lane, "ch", strip.id);
                    lanes.add (lane);
                }
        if (trig.isArray() && trig.getArray()->contains (juce::var (from)))
            triggers.add (strip.id);
        list.add (c);
    }
    if (auto* autos = js::get (out, "autos").getArray())
        autos->addArray (lanes);
    if (auto* t = trig.getArray())
        t->addArray (triggers);
    return out;
}
} // namespace bb::model
