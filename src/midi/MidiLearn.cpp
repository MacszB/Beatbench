#include "midi/MidiLearn.h"
#include "model/PatternMix.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"

namespace bb::midi
{
namespace
{
struct Parsed
{
    int insert = 0;     // 1-based, 0 for master / asc / tempo / transport
    juce::String key;   // vol pan ... mute solo
};
Parsed parse (const juce::String& t)
{
    if (t.startsWith ("ch") && t.contains ("."))
        return { t.substring (2).upToFirstOccurrenceOf (".", false, false).getIntValue(), t.fromFirstOccurrenceOf (".", false, false) };
    return { 0, t };
}
juce::var channelOf (const juce::var& S, int insert)
{
    const auto* chans = js::get (S, "channels").getArray();
    return chans != nullptr && insert >= 1 && insert <= chans->size() ? chans->getReference (insert - 1) : juce::var();
}
// a mixer knob turns the mix heard in the open pattern
juce::var mixHere (const juce::var& S, const juce::var& ch, const juce::String& key)
{
    return model::isMixKey (key.startsWith ("eq") ? juce::String ("eq") : key) ? model::mixOf (S, model::stripIn (S, js::get (ch, "id").toString())) : ch;
}
std::pair<double, double> rangeOf (const juce::String& key)
{
    if (key == "vol")
        return { 0, 1 };
    return model::paramRange (key);
}
} // namespace

juce::var toVar (const std::vector<Mapping>& maps)
{
    juce::Array<juce::var> a;
    for (auto& m : maps)
        a.add (js::obj ({ { "device", m.device }, { "channel", m.channel }, { "note", m.note }, { "number", m.number }, { "target", m.target }, { "mode", m.mode } }));
    return a;
}

std::vector<Mapping> fromVar (const juce::var& list)
{
    std::vector<Mapping> out;
    if (auto* a = list.getArray())
        for (auto& v : *a)
        {
            Mapping m;
            m.device = js::get (v, "device").toString();
            m.channel = static_cast<int> (js::toNumber (v, "channel"));
            m.note = js::truthy (js::get (v, "note"));
            m.number = static_cast<int> (js::toNumber (v, "number"));
            m.target = js::get (v, "target").toString();
            m.mode = js::get (v, "mode").toString();
            if (m.target.isNotEmpty())
                out.push_back (m);
        }
    return out;
}

bool isTransport (const juce::String& t) { return t == "play" || t == "stop" || t == "record"; }
bool isButton (const juce::String& t) { return isTransport (t) || t.endsWith (".mute") || t.endsWith (".solo"); }

juce::String label (const juce::var& S, const juce::String& t)
{
    if (t.startsWith ("plug:"))
    {
        // plug:<channel id or g>:<slot>:<index>:<parameter name>
        const auto parts = juce::StringArray::fromTokens (t, ":", "");
        const auto ch = parts[1];
        const auto who = model::stripName (S, ch);
        return (who.isNotEmpty() ? who : juce::String ("A plug-in")) + " " + t.fromLastOccurrenceOf (":", false, false);
    }
    if (t == "play" || t == "stop" || t == "record")
        return t.substring (0, 1).toUpperCase() + t.substring (1);
    if (t == "tempo")
        return "Tempo";
    if (t == "master.vol")
        return "Master volume";
    if (t == "master.wid")
        return "Master width";
    if (t == "asc.amt")
        return "Sidechain depth";
    const auto p = parse (t);
    const auto ch = channelOf (S, p.insert);
    const auto who = js::truthy (ch) ? js::get (ch, "name").toString() : "Insert " + juce::String (p.insert);
    if (p.key == "mute")
        return who + " on/off";
    if (p.key == "solo")
        return who + " solo";
    return who + " " + model::paramName (p.key).toLowerCase();
}

juce::String sourceText (const Mapping& m)
{
    return (m.note ? "note " + model::sciName (m.number) : "CC " + juce::String (m.number)) + (m.channel > 0 ? " (channel " + juce::String (m.channel) + ")" : juce::String())
         + " on " + (m.device.isNotEmpty() ? m.device : juce::String ("any device"));
}

std::optional<double> get (const juce::var& S, const juce::String& t)
{
    if (isTransport (t))
        return 0.0;
    if (t == "tempo")
        return (js::toNumber (S, "bpm") - 40) / 200;
    if (t == "master.vol")
        return js::toNumber (S, "master") / 1.2;
    if (t == "master.wid")
        return (js::isNullish (js::get (S, "mwid")) ? 1.0 : js::toNumber (S, "mwid")) / 2;
    if (t == "asc.amt")
        return js::toNumber (model::ascOf (S), "amt");
    const auto p = parse (t);
    auto ch = channelOf (S, p.insert);
    if (! js::truthy (ch))
        return std::nullopt;
    if (p.key != "mute" && p.key != "solo")
        ch = mixHere (S, ch, p.key);
    if (p.key == "mute" || p.key == "solo")
        return js::truthy (js::get (ch, p.key)) ? 1.0 : 0.0;
    const auto [lo, hi] = rangeOf (p.key);
    const double v = p.key.startsWith ("eq") ? js::toNumber (js::get (ch, "eq")[p.key.getTrailingIntValue()]) : js::toNumber (ch, p.key);
    return juce::jlimit (0.0, 1.0, (v - lo) / std::max (1e-9, hi - lo));
}

bool set (juce::var& S, const juce::String& t, double v)
{
    v = juce::jlimit (0.0, 1.0, v);
    if (t == "tempo")
    {
        js::set (S, "bpm", std::round ((40 + v * 200) * 10) / 10);
        return true;
    }
    if (t == "master.vol")
    {
        js::set (S, "master", v * 1.2);
        return true;
    }
    if (t == "master.wid")
    {
        js::set (S, "mwid", v * 2);
        return true;
    }
    if (t == "asc.amt")
    {
        js::set (model::ascEnsure (S), "amt", v);
        return true;
    }
    const auto p = parse (t);
    auto ch = channelOf (S, p.insert);
    if (! js::truthy (ch) || isTransport (t))
        return false;
    if (p.key == "mute" || p.key == "solo")
    {
        js::set (ch, p.key, v >= .5);
        return true;
    }
    ch = mixHere (S, ch, p.key);
    const auto [lo, hi] = rangeOf (p.key);
    const double x = lo + v * (hi - lo);
    if (p.key.startsWith ("eq"))
    {
        if (auto* eq = js::get (ch, "eq").getArray(); eq != nullptr && p.key.getTrailingIntValue() < eq->size())
            eq->set (p.key.getTrailingIntValue(), x);
        return true;
    }
    js::set (ch, p.key, x);
    return true;
}

std::optional<double> move (Mapping& m, double current, int value)
{
    if (m.mode == "rel")
    {
        // two's complement steps: 1..63 up, 65..127 down (64 = none)
        const int d = value == 64 ? 0 : value < 64 ? value : value - 128;
        if (d == 0)
            return std::nullopt;
        return juce::jlimit (0.0, 1.0, current + d / 127.0);
    }
    const double v = value / 127.0;
    const double was = m.last;
    m.last = v;
    if (! m.caught)
    {
        // soft takeover: catch the parameter when the hardware reaches it or passes it
        const bool near = std::abs (v - current) <= 1.5 / 127;
        const bool crossed = was >= 0 && ((was - current) * (v - current) <= 0);
        if (! near && ! crossed)
            return std::nullopt;
        m.caught = true;
    }
    return v;
}
} // namespace bb::midi
