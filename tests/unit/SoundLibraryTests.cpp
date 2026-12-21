#include "model/Project.h"
#include "model/JsValue.h"
#include "model/SoundLibrary.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

TEST_CASE ("My sounds keeps folders and sounds, in name order", "[library]")
{
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-lib-test", ".json");
    {
        model::SoundLibrary L (f);
        const auto drums = L.newFolder ({}, "Drums");
        CHECK (L.newFolder ({}, "drums") != drums);
        CHECK (L.folders ({})[1]->name == "drums 2"); // names stay apart, case aside
        const auto kicks = L.newFolder (drums, "Kicks");
        L.addItem ("sm1", "Kick 10", kicks, 1, 1);
        L.addItem ("sm2", "Kick 2", kicks, 1, 1);
        L.addItem ("sm3", "Loop", {}, 4, 2);
        CHECK (L.addItem ("sm3", "Loop again", {}, 4, 2) == L.items ({})[0]->id); // the same sound once per folder
        CHECK (L.items (kicks)[0]->name == "Kick 2");
        CHECK (L.count (drums) == 2);
        CHECK (L.count ({}) == 3);
        CHECK (L.path (kicks) == "Drums / Kicks");
        CHECK (! L.moveFolder (drums, kicks)); // not inside itself
        CHECK (L.search ("kick").size() == 2);
        CHECK (L.search ("drums").size() == 2); // by folder
        CHECK (L.search ("loop kick").empty());
    }
    model::SoundLibrary again (f);
    CHECK (again.count ({}) == 3);
    const auto drums = again.folders ({})[0]->id;
    const auto gone = again.deleteFolder (drums);
    CHECK (gone.size() == 2);
    CHECK (again.count ({}) == 1);
    CHECK (again.undo());
    CHECK (again.count ({}) == 3);
    f.deleteFile();
}

TEST_CASE ("a My sounds backup merges by folder name", "[library]")
{
    model::SoundLibrary L;
    const auto a = L.newFolder ({}, "Vox");
    L.addItem ("sm1", "Hey", a, 1, 1);
    const auto backup = juce::JSON::parse (R"({"beatbenchSounds":1,"folders":[{"id":"fX","name":"vox","parent":null},{"id":"fY","name":"New","parent":"fX"}],
        "items":[{"id":"i1","sid":"sm1","name":"Hey","folder":"fX"},{"id":"i2","sid":"sm2","name":"Ho","folder":"fY"}]})");
    CHECK (L.merge (backup) == 1); // Hey is already in Vox
    REQUIRE (L.folders (a).size() == 1);
    CHECK (L.folders (a)[0]->name == "New");
    CHECK (L.items (L.folders (a)[0]->id)[0]->name == "Ho");
}

TEST_CASE ("a groove becomes a new pattern with the channels it needs", "[library]")
{
    auto S = model::blank (16, 120);
    const int before = js::get (S, "channels").size();
    const auto& g = model::SoundCatalog::builtInGrooves().front();
    const auto p = model::applyGroove (S, g);
    CHECK (js::looseEquals (js::get (S, "cur"), js::get (p, "id")));
    CHECK (static_cast<double> (js::get (S, "bpm")) == g.bpm);
    CHECK (js::get (S, "channels").size() >= before);
    // the first part's steps are in the pattern
    const auto& [type, str] = g.parts.front();
    juce::var ch;
    for (auto& c : *js::get (S, "channels").getArray())
        if (js::get (c, "type").toString() == type)
            ch = c;
    REQUIRE (js::truthy (ch));
    const auto steps = js::get (model::cell (p, js::get (ch, "id").toString()), "steps");
    CHECK (static_cast<int> (steps[0]) == (str[0] == 'x' ? 1 : 0));
}
