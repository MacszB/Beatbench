#include "model/EffectPlaces.h"
#include "model/PatternMix.h"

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
    for (auto& s : mixStrips (S))
        out.add (s.id);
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
    return strip == "master" ? js::get (S, "masterFx") : js::get (mixOf (S, strip), "fx");
}

void addEffectTo (juce::var& S, const juce::String& strip, const juce::var& slot)
{
    auto owner = mixOf (S, strip);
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

namespace
{
juce::StringArray stripsOf (const juce::var& S, const juce::String& channel) // the shared mix, and the patterns' own
{
    juce::StringArray out;
    for (auto& s : mixStrips (S))
        if (channelOfStrip (s.id) == channel)
            out.add (s.id);
    return out;
}
// (one of the same kind that a pattern's own mix began with is replaced, not doubled)
void dropKind (const juce::var& S, const juce::String& strip, const juce::var& pluginId)
{
    if (auto* list = effectList (S, strip).getArray())
        for (int i = list->size(); --i >= 0;)
            if (js::get (list->getReference (i), "id") == pluginId)
                list->remove (i);
}
juce::String patternOf (const juce::var& S, const juce::String& strip) { return js::get (pat (S, strip.fromFirstOccurrenceOf ("@", false, false)), "name").toString(); }
} // namespace

EffectAffects effectAffects (const juce::var& S, const juce::String& uid)
{
    EffectAffects a;
    bool shared = false;
    for (auto& p : effectPlaces (S, uid))
    {
        if (p.strip == "master")
            a.song = true;
        else
        {
            a.channels.addIfNotAlreadyThere (channelOfStrip (p.strip));
            shared = shared || ! p.strip.contains ("@");
        }
    }
    a.scope = a.channels.isEmpty() ? EffectScope::song
            : a.channels.size() > 1 || a.song ? EffectScope::several
            : shared ? EffectScope::everyPattern : EffectScope::thisPattern;
    return a;
}

juce::String affectsText (const juce::var& S, const juce::String& uid)
{
    const auto a = effectAffects (S, uid);
    if (a.channels.isEmpty())
        return "the whole song";
    const auto places = effectPlaces (S, uid);
    juce::StringArray names;
    for (auto& ch : a.channels)
    {
        // in some patterns only?
        juce::StringArray in, not_;
        bool shared = false;
        for (auto& strip : stripsOf (S, ch))
        {
            const bool here = std::any_of (places.begin(), places.end(), [&] (auto& p) { return p.strip == strip; });
            if (! strip.contains ("@"))
                shared = here;
            else
                (here ? in : not_).add (patternOf (S, strip));
        }
        auto n = js::get (chan (S, ch), "name").toString();
        if (! shared)
            n << (a.channels.size() == 1 ? ", in " : " in ") << in.joinIntoString (" and ");
        else if (! not_.isEmpty())
            n << (a.channels.size() == 1 ? ", except in " : " except in ") << not_.joinIntoString (" and ");
        names.add (n);
    }
    if (a.song)
        names.insert (0, "the whole song");
    if (names.size() == 1)
        return "only " + names[0];
    if (names.size() > 4)
        return juce::String (names.size()) + " sounds";
    const auto last = names[names.size() - 1];
    names.remove (names.size() - 1);
    return names.joinIntoString (", ") + " and " + last;
}

juce::String setEffectScope (juce::var& S, const juce::String& uid, EffectScope scope, const juce::StringArray& channels, bool linked, const juce::String& inPattern)
{
    const auto slot = effectSlot (S, uid);
    if (! slot.isObject() || (scope != EffectScope::song && channels.isEmpty()))
        return uid;
    const auto was = effectPlaces (S, uid);
    juce::StringArray strips;
    if (scope == EffectScope::song)
        strips.add ("master");
    else if (scope == EffectScope::thisPattern)
    {
        const auto ch = channels[0], pattern = inPattern.isNotEmpty() ? inPattern : js::get (curPat (S), "id").toString(), own = ch + "@" + pattern;
        if (! canOwnMix (chan (S, ch)))
            return uid;
        const bool isNew = ! mixOf (S, own).isObject();
        const auto shared = effectList (S, ch);
        int at = -1;
        for (int i = 0; shared.isArray() && i < shared.size(); ++i)
            for (auto& p : was)
                if (js::get (shared[i], "uid").toString() == p.uid)
                    at = i;
        setOwnMix (S, ch, pattern, true);
        if (isNew && at >= 0)
        {
            // the copy the new mix began with is this effect: it moves there, the same one
            const auto mine = shared[at];
            effectList (S, own).getArray()->set (at, js::deepCopy (mine));
            js::get (chan (S, ch), "fx").getArray()->remove (at);
        }
        else if (std::none_of (was.begin(), was.end(), [&] (auto& p) { return p.strip == own; }))
            dropKind (S, own, js::get (slot, "id"));
        strips.add (own);
    }
    else
        for (auto& ch : channels)
        {
            if (ch == "master")
                continue; // (below)
            // a sound it is on already keeps the patterns it has there; a new one gets it in all of them
            juce::StringArray have;
            for (auto& p : was)
                if (channelOfStrip (p.strip) == ch)
                    have.add (p.strip);
            for (auto& strip : scope == EffectScope::everyPattern || have.isEmpty() ? stripsOf (S, ch) : have)
            {
                strips.add (strip);
                if (scope == EffectScope::everyPattern && ! have.contains (strip))
                    dropKind (S, strip, js::get (slot, "id"));
            }
        }
    if (scope == EffectScope::several && channels.contains ("master"))
        strips.add ("master");
    strips.removeEmptyStrings();
    placeEffect (S, uid, strips, linked);
    if (effectSlot (S, uid).isObject())
        return uid;
    for (auto& p : was)
        if (effectSlot (S, p.uid).isObject())
            return p.uid;
    const auto list = effectList (S, strips[0]);
    return list.isArray() && list.size() > 0 ? js::get (list[list.size() - 1], "uid").toString() : juce::String();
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
