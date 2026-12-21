#include "midi/MidiRoutes.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

TEST_CASE ("a keyboard with no routes plays the selected channel", "[midiroutes]")
{
    const juce::StringArray chans { "kick", "bass", "keys" };
    const auto h = midi::resolve ({}, chans, "bass", "dev1", "Keystation", 1, 60, 127);
    REQUIRE (h.size() == 1);
    CHECK (h[0].channel == "bass");
    CHECK (h[0].route == -1);
    CHECK (h[0].velocity == 1.0);
    CHECK (midi::resolve ({}, chans, "vox", "dev1", "Keystation", 1, 60, 100).empty()); // a vocal track is not a target
}

TEST_CASE ("routes split, layer and keep to their device and channel", "[midiroutes]")
{
    const juce::StringArray chans { "bass", "keys", "pad", "lead" };
    std::vector<midi::Route> r (4);
    r[0].device = "A"; r[0].hi = 59; r[0].target = "bass"; r[0].transpose = -12;      // split: left hand bass an octave down
    r[1].device = "A"; r[1].lo = 60; r[1].target = "keys";                            // right hand keys
    r[2].device = "A"; r[2].lo = 60; r[2].target = "pad"; r[2].velocity = "fixed";    // layered with a pad
    r[3].device = "B-new-id"; r[3].deviceName = "UR22mkII"; r[3].channel = 2; r[3].target = "sel"; // the second input, channel 2 only
    auto low = midi::resolve (r, chans, "lead", "A", "Keyboard", 1, 48, 100);
    REQUIRE (low.size() == 1);
    CHECK (low[0].channel == "bass");
    CHECK (low[0].note == 36);
    auto high = midi::resolve (r, chans, "lead", "A", "Keyboard", 1, 64, 64);
    REQUIRE (high.size() == 2);
    CHECK (high[0].channel == "keys");
    CHECK (high[1].channel == "pad");
    CHECK (high[1].velocity == 100 / 127.0);
    // the second device: matched by name though its identifier changed, and only on MIDI channel 2
    CHECK (midi::resolve (r, chans, "lead", "B-old-id", "UR22mkII", 1, 60, 100).empty());
    auto two = midi::resolve (r, chans, "lead", "B-old-id", "UR22mkII", 2, 60, 100);
    REQUIRE (two.size() == 1);
    CHECK (two[0].channel == "lead");
    // a third device with no routes plays the selected channel
    CHECK (midi::resolve (r, chans, "pad", "C", "Pads", 5, 60, 100)[0].channel == "pad");
}

TEST_CASE ("routes are saved in the project", "[midiroutes]")
{
    auto S = model::blank (16, 120);
    midi::Route a;
    a.id = "r1"; a.device = "A"; a.deviceName = "Keys"; a.channel = 3; a.lo = 10; a.hi = 70; a.transpose = 7; a.velocity = "soft"; a.target = "x"; a.bendRange = 12;
    midi::setRoutes (S, { a });
    const auto back = midi::routesOf (juce::JSON::parse (model::projectToJson (S)));
    REQUIRE (back.size() == 1);
    CHECK (back[0].channel == 3);
    CHECK (back[0].transpose == 7);
    CHECK (back[0].velocity == "soft");
    CHECK (back[0].bendRange == 12);
    CHECK (midi::shapeVelocity (back[0], 32) > 32 / 127.0);
}
