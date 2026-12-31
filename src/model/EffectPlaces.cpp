#include "model/EffectPlaces.h"

#include "model/Project.h"

#include <set>

namespace bb::model
{
namespace
{
juce::String newUid() { return juce::Uuid().toString().substring (0, 8); }
juce::StringArray allStrips (const juce::var& S)
{
    juce::StringArray out { "master" };
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            out.add (js::get (c, "id").toString());
    return out;
}
juce::String groupOf (const juce::var& slot)
{
    const auto g = js::get (slot, "group").toString();
    return g.isNotEmpty() ? g : js::get (slot, "uid").toString();
}
} // namespace

juce::var effectList (const juce::var& S, const juce::String& strip)
{
    return strip == "master" ? js::get (S, "masterFx") : js::get (chan (S, strip), "fx");
}

void addEffectTo (juce::var& S, const juce::String& strip, const juce::var& slot)
{
    auto owner = strip == "master" ? S : chan (S, strip);
    if (! owner.isObject())
        return;
    const char* key = strip == "master" ? "masterFx" : "fx";
    if (! js::get (owner, key).isArray())
        js::set (owner, key, juce::Array<juce::var>());
    js::get (owner, key).getArray()->add (slot);
}

juce::var effectSlot (const juce::var& S, const juce::String& uid)
{
    for (auto& strip : allStrips (S))
        if (const auto list = effectList (S, strip); list.isArray())
            for (auto& slot : *list.getArray())
                if (js::get (slot, "uid").toString() == uid)
                    return slot;
    return {};
}

std::vector<EffectPlace> effectPlaces (const juce::var& S, const juce::String& uid)
{
    std::vector<EffectPlace> out;
    const auto mine = effectSlot (S, uid);
    if (! mine.isObject())
        return out;
    const auto group = groupOf (mine);
    for (auto& strip : allStrips (S))
        if (const auto list = effectList (S, strip); list.isArray())
            for (auto& slot : *list.getArray())
                if (groupOf (slot) == group)
                    out.push_back ({ strip, js::get (slot, "uid").toString() });
    return out;
}

void placeEffect (juce::var& S, const juce::String& uid, const juce::StringArray& strips, bool linked)
{
    const auto from = effectSlot (S, uid);
    if (! from.isObject() || strips.isEmpty())
        return;
    const auto group = groupOf (from);
    const auto copy = js::deepCopy (from);
    juce::StringArray have;
    for (auto& p : effectPlaces (S, uid))
    {
        auto* list = effectList (S, p.strip).getArray();
        for (int i = list->size(); --i >= 0;)
            if (js::get (list->getReference (i), "uid").toString() == p.uid)
            {
                if (! strips.contains (p.strip))
                {
                    list->remove (i);
                    continue;
                }
                auto slot = list->getReference (i);
                js::set (slot, "group", group);
                js::set (slot, "linked", linked);
                if (linked)
                    js::set (slot, "state", js::get (copy, "state"));
            }
        have.addIfNotAlreadyThere (p.strip);
    }
    for (auto& strip : strips)
        if (! have.contains (strip))
        {
            auto slot = js::deepCopy (copy);
            js::set (slot, "uid", newUid());
            js::set (slot, "group", group);
            js::set (slot, "linked", linked);
            addEffectTo (S, strip, slot);
        }
}

bool ownEffectIds (juce::var& S)
{
    std::set<juce::String> seen;
    bool changed = false;
    for (auto& strip : allStrips (S))
        if (const auto list = effectList (S, strip); list.isArray())
            for (auto& slot : *list.getArray())
                if (! seen.insert (js::get (slot, "uid").toString()).second)
                {
                    const auto id = newUid();
                    if (js::get (slot, "group").toString().isEmpty())
                        js::set (slot, "group", id); // (a copy of its own, not another place of the first)
                    js::set (slot, "uid", id);
                    seen.insert (id);
                    changed = true;
                }
    return changed;
}
} // namespace bb::model
