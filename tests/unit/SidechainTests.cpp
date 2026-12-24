#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

TEST_CASE ("the sidechain's curve and its shapes", "[sidechain]")
{
    const auto& pump = model::ascShapes().at ("pump");
    CHECK (model::ascCurve (pump, 0) == 1);
    CHECK (model::ascCurve (pump, .03) == 0);    // down
    CHECK (model::ascCurve (pump, 1) == 1);      // back up
    CHECK (model::ascCurve (pump, .5) > .5);     // tension -.45: comes back fast
    CHECK (model::ascBend (.5, 0) == .5);
    CHECK (model::ascBend (.5, .5) < .5);
    // an old project's settings come up to date
    auto S = model::blank (16, 120);
    auto old = js::object();
    js::set (old, "on", true);
    js::set (old, "src", "half");
    js::set (old, "rel", .3);
    juce::Array<juce::var> ex { "x1" };
    js::set (old, "ex", ex);
    js::set (S, "asc", old);
    const auto a = model::ascEnsure (S);
    CHECK (js::get (a, "src").toString() == "rhythm");
    CHECK (static_cast<int> (js::get (a, "steps")[8]) == 1);
    CHECK (static_cast<int> (js::get (a, "steps")[1]) == 0); // "half" was every second 16th
    CHECK (static_cast<int> (js::get (a, "len")) == 4);
    CHECK (js::get (js::get (js::get (a, "chans"), "x1"), "on").isBool());
    CHECK (js::get (a, "curve").size() == 4);
}

TEST_CASE ("the automatic sidechain ducks the pad under the kick", "[sidechain]")
{
    // a kick on every beat and a pad holding a chord, rendered with the sidechain off and on
    auto S = model::blank (16, 120);
    auto* chans = js::get (S, "channels").getArray();
    juce::var kick, pad;
    for (auto& c : *chans)
        if (js::get (c, "type").toString() == "kick")
            kick = c;
    pad = model::mkCh ("pad");
    chans->add (pad);
    for (auto& c : *chans)
        if (! js::looseEquals (js::get (c, "id"), js::get (kick, "id")) && ! js::looseEquals (js::get (c, "id"), js::get (pad, "id")))
            js::set (c, "mute", true);
    auto p = model::curPat (S);
    auto kc = model::cell (p, js::get (kick, "id").toString());
    for (int i : { 0, 4, 8, 12 })
        js::get (kc, "steps").getArray()->set (i, 1);
    auto pc = model::cell (p, js::get (pad, "id").toString());
    juce::Array<juce::var> notes;
    for (int n : { 60, 64, 67 })
    {
        auto x = js::object();
        js::set (x, "p", n);
        js::set (x, "s", 0);
        js::set (x, "l", 16);
        js::set (x, "v", .8);
        notes.add (x);
    }
    js::set (pc, "notes", notes);
    js::set (S, "mode", "pattern");
    js::set (kick, "vol", 0.0); // the kick triggers but is not heard: what is left is the pad
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.sampleRate = 48000;
    o.tail = false;
    const auto off = engine::renderSong (S, o);
    auto a = model::ascEnsure (S);
    js::set (a, "on", true);
    js::set (a, "amt", 1.0);
    const auto on = engine::renderSong (S, o);
    // the pad's level just after the third beat (where the curve is at the bottom) and just before the fourth
    const auto rms = [] (const std::vector<float>& x, double from, double to)
    {
        double s = 0;
        const auto a0 = static_cast<size_t> (from * 48000), b0 = static_cast<size_t> (to * 48000);
        for (size_t i = a0; i < b0; ++i)
            s += x[i] * x[i];
        return std::sqrt (s / static_cast<double> (b0 - a0));
    };
    const double lead = .02, beat = .5;
    const double dipOff = rms (off.left, lead + 2 * beat + .005, lead + 2 * beat + .012), dipOn = rms (on.left, lead + 2 * beat + .005, lead + 2 * beat + .012); // the pump's bottom: 3 to 15 ms in
    const double restOff = rms (off.left, lead + 3 * beat - .05, lead + 3 * beat - .01), restOn = rms (on.left, lead + 3 * beat - .05, lead + 3 * beat - .01);
    // the lowest point in 2 ms steps over the 40 ms after the beat (the master section's look-ahead
    // and oversampling move all of the output about 10 ms later)
    double lowest = 1;
    for (int k = 0; k < 20; ++k)
        lowest = std::min (lowest, rms (on.left, lead + 2 * beat + k * .002, lead + 2 * beat + (k + 1) * .002)
                                       / std::max (1e-9, rms (off.left, lead + 2 * beat + k * .002, lead + 2 * beat + (k + 1) * .002)));
    INFO ("lowest " << lowest << ", before the next beat " << restOn << " of " << restOff);
    juce::ignoreUnused (dipOn, dipOff);
    CHECK (lowest < .1);            // ducked right after the kick
    CHECK (restOn > restOff * .85); // and back up before the next one
}


#include "sidechain/Autopilot.h"

TEST_CASE ("autopilot listens to the demo's kick and sets the depths", "[sidechain]")
{
    auto S = model::demo();
    auto a = model::ascEnsure (S);
    js::set (a, "on", true);
    const auto sig0 = sidechain::signature (S);
    CHECK (sig0.isNotEmpty());
    const auto r = sidechain::run (S);
    REQUIRE (r.ran);
    CHECK (r.kickName.isNotEmpty());
    CHECK (r.f0 > 30);
    CHECK (r.f0 < 200);
    CHECK (r.curve);
    CHECK (js::get (a, "shape").toString() == "auto");
    CHECK (r.split >= 70);
    CHECK (r.depths >= 2);
    // drums left out, melodic channels ducked with a depth
    for (auto& c : *js::get (S, "channels").getArray())
    {
        const auto o = js::get (js::get (a, "chans"), js::get (c, "id").toString());
        if (model::isKick (c))
            continue;
        if (model::isDrum (c))
            CHECK (! js::truthy (js::get (o, "on")));
        else
        {
            CHECK (js::truthy (js::get (o, "on")));
            CHECK (js::toNumber (js::get (o, "depth")) >= .15);
        }
    }
    // a hand-set depth is left alone the next time
    juce::var pad;
    for (auto& c : *js::get (S, "channels").getArray())
        if (js::get (c, "name").toString() == "Pad")
            pad = c;
    REQUIRE (js::truthy (pad));
    const auto id = js::get (pad, "id").toString();
    auto o = js::get (js::get (a, "chans"), id);
    js::set (o, "depth", .2);
    js::set (js::get (js::get (js::get (a, "ap"), "locks"), "chans"), id, true);
    sidechain::run (S);
    CHECK (js::toNumber (js::get (js::get (js::get (a, "chans"), id), "depth")) == .2);
}

TEST_CASE ("autopilot on a copy in the background sets the project the same, and stops when told", "[sidechain]")
{
    auto here = model::demo();
    js::set (model::ascEnsure (here), "on", true);
    auto there = js::deepCopy (here);
    auto direct = js::deepCopy (here);
    sidechain::run (direct);
    const std::atomic<bool> go { false };
    const auto r = sidechain::run (there, &go);
    REQUIRE (r.ran);
    js::set (js::get (here, "asc"), "depth", .37); // changed by hand while it listened: stays
    sidechain::apply (here, there, r);
    const auto a = js::get (here, "asc"), b = js::get (direct, "asc");
    for (auto* k : { "len", "curve", "shape", "preset", "base", "xover" })
        CHECK (juce::JSON::toString (js::get (a, k)) == juce::JSON::toString (js::get (b, k)));
    for (auto& c : *js::get (here, "channels").getArray())
    {
        const auto id = js::get (c, "id").toString();
        CHECK (juce::JSON::toString (js::get (js::get (a, "chans"), id)) == juce::JSON::toString (js::get (js::get (b, "chans"), id)));
    }
    CHECK (js::toNumber (js::get (a, "depth")) == .37);
    const std::atomic<bool> stopped { true };
    auto copy = js::deepCopy (here);
    const auto none = sidechain::run (copy, &stopped);
    CHECK_FALSE (none.ran);
    const auto was = juce::JSON::toString (here);
    sidechain::apply (here, copy, none);
    CHECK (juce::JSON::toString (here) == was);
}
