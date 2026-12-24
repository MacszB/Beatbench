#include "model/Battle.h"

#include "platform/SaveLater.h"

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

juce::var toVar (const juce::StringArray& s)
{
    juce::Array<juce::var> a;
    for (auto& x : s)
        a.add (x);
    return a;
}
} // namespace

void Battle::load (juce::File folder)
{
    file = folder.getChildFile ("battle.json");
    platform::finishSaves();
    const auto d = juce::JSON::parse (file);
    started = static_cast<juce::int64> (d.getProperty ("started", 0));
    seen = strings (d.getProperty ("seen", {}));
    sids = strings (d.getProperty ("sids", {}));
    list.load (folder.getChildFile ("sounds.json"));
    list.onChange = [this] { if (onChange) onChange(); };
    last = {};
}

void Battle::save() const
{
    if (file == juce::File())
        return;
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    o->setProperty ("started", started);
    o->setProperty ("seen", toVar (seen));
    o->setProperty ("sids", toVar (sids));
    file.getParentDirectory().createDirectory();
    platform::saveLater (file, juce::JSON::toString (v, true));
}

void Battle::changed()
{
    save();
    if (onChange)
        onChange();
}

void Battle::start()
{
    if (isOn())
        return;
    started = juce::Time::currentTimeMillis();
    seen.clear();
    last = {};
    list.setOpen ({}, true);
    changed();
}

int Battle::finish()
{
    if (! isOn())
        return 0;
    const int n = list.count ({});
    last = { started, seen, list.toVar() };
    started = 0;
    seen.clear();
    list.fromVar ({});
    list.save();
    changed();
    return n;
}

bool Battle::undoFinish()
{
    if (last.started == 0 || isOn())
        return false;
    started = last.started;
    seen = last.seen;
    list.fromVar (last.list);
    list.setOpen ({}, true); // (saves it)
    last = {};
    changed();
    return true;
}

void Battle::take (const juce::String& key)
{
    if (seen.addIfNotAlreadyThere (key))
        save();
}

void Battle::brought (const juce::String& sid)
{
    if (sids.addIfNotAlreadyThere (sid))
        save();
}

juce::StringArray Battle::leftovers (const std::function<bool (const juce::String&)>& inUse)
{
    juce::StringArray gone, kept;
    for (auto& sid : sids)
        (list.bySid (sid) != nullptr || inUse (sid) ? kept : gone).add (sid);
    if (! gone.isEmpty())
    {
        sids = kept;
        save();
    }
    return gone;
}
} // namespace bb::model
