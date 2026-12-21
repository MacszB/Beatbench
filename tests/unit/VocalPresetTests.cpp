#include "model/JsValue.h"
#include "model/Project.h"
#include "model/VocalPresets.h"

#include <catch2/catch_test_macros.hpp>

namespace js = bb::js;

TEST_CASE ("Vocal presets: your own, and what a new vocal track starts as", "[vocals]")
{
    auto ch = bb::model::mkVocal ("Vocals");
    // a voice of your own: robot on, a harmony
    auto vox = js::get (ch, "vox");
    js::set (js::get (vox, "fx"), "robot", .7);
    js::set (js::get (vox, "harm"), "a", "+3");
    js::set (js::get (vox, "tune"), "key", 9);
    // a built-in name is refused
    CHECK_FALSE (bb::model::saveVocalPreset (ch, "soft tune", juce::var()).has_value());
    const auto mine = bb::model::saveVocalPreset (ch, "My robot", juce::var());
    REQUIRE (mine.has_value());
    REQUIRE (mine->size() == 1);
    const auto p = (*mine)[0];
    CHECK (js::get (p, "name").toString() == "My robot");
    CHECK (js::toNumber (js::get (js::get (p, "fx"), "robot")) == .7);
    CHECK (js::isNullish (js::get (js::get (p, "tune"), "key"))); // the key stays with the track
    // saving again under the same name replaces it
    CHECK (bb::model::saveVocalPreset (ch, "My robot", juce::var (*mine))->size() == 1);
    // the list: built in, then yours as "Mine"
    const auto all = bb::model::allVocalPresets (juce::var (*mine));
    CHECK (all.size() == bb::model::vocalPresets().size() + 1);
    CHECK (js::get (all.getLast(), "cat").toString() == "Mine");
    // a new vocal track as Settings say: your preset, noise cancel off
    auto fresh = bb::model::mkVocal ("Vocals 2");
    bb::model::newVocalDefaults (fresh, "My robot", false, juce::var (*mine));
    CHECK (js::get (js::get (fresh, "vox"), "preset").toString() == "My robot");
    CHECK (js::toNumber (js::get (js::get (js::get (fresh, "vox"), "fx"), "robot")) == .7);
    CHECK_FALSE (js::truthy (js::get (js::get (js::get (fresh, "vox"), "clean"), "on")));
    // a built-in preset and noise cancel on
    auto other = bb::model::mkVocal ("Vocals 3");
    bb::model::newVocalDefaults (other, "Hard tune", true, juce::var());
    CHECK (js::get (js::get (other, "vox"), "preset").toString() == "Hard tune");
    CHECK (js::truthy (js::get (js::get (js::get (other, "vox"), "clean"), "on")));
}
