#include "model/JsValue.h"
#include "model/Project.h"
#include "model/VocalPresets.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

TEST_CASE ("Vocal presets: the web app's list, set the voice but keep the key", "[vocals]")
{
    const auto& list = model::vocalPresets();
    REQUIRE (list.size() == 27);
    CHECK (js::get (list[0], "name").toString() == "Natural");
    CHECK (js::get (list[26], "name").toString() == "Choir");

    auto ch = model::mkVocal();
    auto vox = js::get (ch, "vox");
    js::set (js::get (vox, "tune"), "key", 4);
    js::set (js::get (vox, "clean"), "on", true);
    js::set (js::get (vox, "fx"), "growl", .9);

    juce::var hyper;
    for (auto& p : list)
        if (js::get (p, "name").toString() == "Hyperpop")
            hyper = p;
    model::vocalPresetInto (ch, hyper);
    vox = js::get (ch, "vox");
    CHECK (js::get (vox, "preset").toString() == "Hyperpop");
    CHECK (static_cast<int> (js::get (js::get (vox, "tune"), "key")) == 4);         // kept
    CHECK (js::truthy (js::get (js::get (vox, "clean"), "on")));                     // kept
    CHECK (static_cast<double> (js::get (js::get (vox, "fx"), "growl")) == 0.0);     // reset
    CHECK (static_cast<double> (js::get (js::get (vox, "fx"), "pitch")) == 3.0);     // from the preset
    CHECK (js::get (js::get (vox, "harm"), "a").toString() == js::get (js::get (model::vox0(), "harm"), "a").toString());

    juce::var choir = list[26];
    model::vocalPresetInto (ch, choir);
    vox = js::get (ch, "vox");
    CHECK (js::get (js::get (vox, "harm"), "a").toString() == "+3");
    CHECK (js::get (js::get (vox, "harm"), "b").toString() == "-4");
    CHECK (js::truthy (js::get (js::get (vox, "tune"), "on")));
}
