#include "midi/MidiLearn.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

TEST_CASE ("MIDI learn: targets by insert number, values as 0..1", "[midilearn]")
{
    auto S = model::demo();
    const auto ch1 = js::get (S, "channels")[0];
    CHECK (midi::label (S, "ch1.vol") == js::get (ch1, "name").toString() + " volume");
    CHECK (midi::label (S, "tempo") == "Tempo");
    REQUIRE (midi::set (S, "ch1.vol", .5));
    CHECK (std::abs (js::toNumber (ch1, "vol") - .5) < 1e-9);
    CHECK (std::abs (*midi::get (S, "ch1.vol") - .5) < 1e-9);
    REQUIRE (midi::set (S, "ch1.eq0", 1));
    CHECK (js::toNumber (js::get (ch1, "eq")[0]) == 12);
    REQUIRE (midi::set (S, "ch1.mute", 1));
    CHECK (js::truthy (js::get (ch1, "mute")));
    REQUIRE (midi::set (S, "tempo", .4));
    CHECK (js::toNumber (S, "bpm") == 120);
    CHECK_FALSE (midi::get (S, "ch99.vol").has_value());
    CHECK_FALSE (midi::set (S, "ch99.vol", .2));
    CHECK (midi::isButton ("play"));
    CHECK (midi::isButton ("ch3.solo"));
    CHECK_FALSE (midi::isButton ("ch3.pan"));
    // saved and read back
    std::vector<midi::Mapping> maps { { "Launchkey", 1, false, 21, "ch1.vol", "abs" }, { "", 0, true, 36, "play", "toggle" } };
    const auto back = midi::fromVar (juce::JSON::parse (juce::JSON::toString (midi::toVar (maps))));
    REQUIRE (back.size() == 2);
    CHECK (back[1].note);
    CHECK (back[1].target == "play");
    CHECK (midi::sourceText (back[0]) == "CC 21 (channel 1) on Launchkey");
}

TEST_CASE ("MIDI learn: soft takeover and relative encoders", "[midilearn]")
{
    midi::Mapping m { "", 0, false, 7, "ch1.vol", "abs" };
    // the parameter is at .5; the knob starts low: nothing moves until it reaches the parameter
    CHECK_FALSE (midi::move (m, .5, 10).has_value());
    CHECK_FALSE (midi::move (m, .5, 40).has_value());
    const auto caught = midi::move (m, .5, 70); // passed .5
    REQUIRE (caught.has_value());
    CHECK (std::abs (*caught - 70 / 127.0) < 1e-9);
    CHECK (midi::move (m, *caught, 20).has_value()); // caught: it follows from now on
    // a relative encoder steps from the current value
    midi::Mapping r { "", 0, false, 8, "ch1.pan", "rel" };
    CHECK (std::abs (*midi::move (r, .5, 1) - (.5 + 1 / 127.0)) < 1e-9);
    CHECK (std::abs (*midi::move (r, .5, 127) - (.5 - 1 / 127.0)) < 1e-9);
    CHECK_FALSE (midi::move (r, .5, 64).has_value());
}
