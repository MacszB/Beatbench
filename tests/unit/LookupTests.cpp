#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

TEST_CASE ("Lookup: notes, keys and triads as in core.js", "[assistant]")
{
    CHECK (model::parseNote ("C4") == 60);
    CHECK (model::parseNote ("A3") == 57);
    CHECK (model::parseNote ("F#2") == 42);
    CHECK (model::parseNote ("Bb1") == 34);
    CHECK (model::parseNote ("c-1") == 0);
    CHECK (model::parseNote (64) == 64);
    CHECK (model::parseNote ("64") == 64);
    CHECK_FALSE (model::parseNote ("H4").has_value());
    CHECK_FALSE (model::parseNote ("C44").has_value());
    CHECK (model::keyIndex ("A") == 9);
    CHECK (model::keyIndex ("Db minor") == 1);
    CHECK (model::keyIndex ("B#") == 0);
    CHECK_FALSE (model::keyIndex ("x").has_value());
    CHECK (model::sciName (60) == "C4");
    CHECK (model::sciName (34) == "A#1");
    CHECK (model::triad ("minor", 0) == std::array<int, 3> { 0, 3, 7 });
    CHECK (model::triad ("minor", 5) == std::array<int, 3> { 8, 12, 15 });
    CHECK (model::triad ("major", 4) == std::array<int, 3> { 7, 11, 14 });
}

TEST_CASE ("Lookup: channels, patterns and sounds by name", "[assistant]")
{
    auto S = model::demo();
    const auto first = js::get (S, "channels")[0];
    CHECK (js::get (model::findCh (S, js::get (first, "name")), "id") == js::get (first, "id"));
    CHECK (js::get (model::findCh (S, js::get (first, "id")), "id") == js::get (first, "id"));
    CHECK_FALSE (js::truthy (model::findCh (S, "no such channel at all")));
    const auto p = js::get (S, "patterns")[0];
    CHECK (js::get (model::findPat (S, js::get (p, "name").toString().toUpperCase()), "id") == js::get (p, "id"));
    CHECK (model::findSound ("kick") == "kick");
    CHECK (model::findSound ("808s: Distorted 808").isNotEmpty());
    CHECK (model::findSound (juce::var()).isEmpty());

    auto c = js::get (S, "channels")[1];
    model::setDuck (c, "abc", std::nullopt, .3);
    CHECK (js::toNumber (js::get (c, "duck"), "amt") == .7);
    CHECK (js::toNumber (js::get (c, "duck"), "rel") == .3);
    model::setDuck (c, {}, std::nullopt, std::nullopt);
    CHECK_FALSE (js::truthy (js::get (c, "duck")));
}

TEST_CASE ("Sidechain model: presets, apply, fit and summary", "[assistant]")
{
    auto S = model::demo();
    auto& a = model::ascEnsure (S);
    CHECK (model::ascPresets().size() == 15);
    model::ascApply (a, model::ascPresets()[11]); // Half-time: its own rhythm
    CHECK (js::get (a, "preset").toString() == "Half-time");
    CHECK (js::get (a, "src").toString() == "rhythm");
    CHECK (model::ascFit (S, a) == 8);
    model::ascApply (a, model::ascPresets()[0]);
    CHECK (js::get (a, "src").toString() == "auto");
    CHECK (model::ascSummary (S).isNotEmpty());
}
