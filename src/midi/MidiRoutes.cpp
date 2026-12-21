#include "midi/MidiRoutes.h"

#include "model/JsValue.h"

#include <cmath>

namespace bb::midi
{
juce::var Route::toVar() const
{
    auto o = js::object();
    js::set (o, "id", id);
    js::set (o, "dev", device);
    js::set (o, "devName", deviceName);
    js::set (o, "ch", channel);
    js::set (o, "lo", lo);
    js::set (o, "hi", hi);
    js::set (o, "tr", transpose);
    js::set (o, "vel", velocity);
    js::set (o, "fixed", fixed);
    js::set (o, "target", target);
    js::set (o, "bend", bendRange);
    return o;
}

Route Route::fromVar (const juce::var& v)
{
    Route r;
    const auto num = [&v] (const char* k, double def) { const auto x = js::get (v, k); return js::isNullish (x) ? def : js::toNumber (x); };
    r.id = js::get (v, "id").toString();
    r.device = js::get (v, "dev").toString();
    r.deviceName = js::get (v, "devName").toString();
    r.channel = std::clamp (static_cast<int> (num ("ch", 0)), 0, 16);
    r.lo = std::clamp (static_cast<int> (num ("lo", 0)), 0, 127);
    r.hi = std::clamp (static_cast<int> (num ("hi", 127)), r.lo, 127);
    r.transpose = std::clamp (static_cast<int> (num ("tr", 0)), -48, 48);
    r.velocity = js::get (v, "vel").toString();
    if (! juce::StringArray { "lin", "soft", "hard", "fixed" }.contains (r.velocity))
        r.velocity = "lin";
    r.fixed = std::clamp (static_cast<int> (num ("fixed", 100)), 1, 127);
    r.target = js::get (v, "target").toString();
    if (r.target.isEmpty())
        r.target = "sel";
    r.bendRange = std::clamp (num ("bend", 2), 0.0, 24.0);
    return r;
}

std::vector<Route> routesOf (const juce::var& S)
{
    std::vector<Route> out;
    if (auto* a = js::get (S, "midiRoutes").getArray())
        for (auto& v : *a)
            out.push_back (Route::fromVar (v));
    return out;
}

void setRoutes (juce::var& S, const std::vector<Route>& routes)
{
    juce::Array<juce::var> a;
    for (auto& r : routes)
        a.add (r.toVar());
    js::set (S, "midiRoutes", a);
}

double shapeVelocity (const Route& r, int velocity)
{
    const double x = std::clamp (velocity / 127.0, 0.0, 1.0);
    if (r.velocity == "fixed")
        return r.fixed / 127.0;
    if (r.velocity == "soft")
        return std::sqrt (x); // light playing comes out louder
    if (r.velocity == "hard")
        return x * x;         // it takes a firm hand to be loud
    return x;
}

std::vector<Hit> resolve (const std::vector<Route>& routes, const juce::StringArray& channels, const juce::String& selected, const juce::String& deviceId,
                          const juce::String& deviceName, int midiChannel, int note, int velocity)
{
    std::vector<Hit> out;
    bool own = false; // the device has routes of its own
    for (size_t i = 0; i < routes.size(); ++i)
    {
        const auto& r = routes[i];
        if (! (r.device == deviceId || (r.device != deviceId && r.deviceName.isNotEmpty() && r.deviceName == deviceName)))
            continue;
        own = true;
        if ((r.channel != 0 && r.channel != midiChannel) || note < r.lo || note > r.hi)
            continue;
        const auto target = r.target == "sel" ? selected : r.target;
        if (! channels.contains (target))
            continue;
        const int n = note + r.transpose;
        if (n < 0 || n > 127)
            continue;
        out.push_back ({ static_cast<int> (i), target, n, shapeVelocity (r, velocity) });
    }
    if (! own && channels.contains (selected))
        out.push_back ({ -1, selected, note, velocity / 127.0 });
    return out;
}
} // namespace bb::midi
