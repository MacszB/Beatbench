#include "model/Project.h"
#include "model/ProjectStore.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-store-test", "");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};
} // namespace

TEST_CASE ("a .bbz project keeps the project JSON exactly", "[store]")
{
    TempDir t;
    const auto json = model::projectToJson (model::demo());
    const auto f = t.dir.getChildFile ("song.bbz");
    REQUIRE (model::saveBbz (f, json).wasOk());
    REQUIRE (f.loadFileAsString().startsWith ("PK"));
    juce::String back;
    REQUIRE (model::loadProjectText (f, back).wasOk());
    CHECK (back == json);
    model::ProjectFile pf;
    CHECK (model::readProjectText (back, pf).wasOk());
    // saving again replaces the file
    REQUIRE (model::saveBbz (f, "{}").wasOk());
    REQUIRE (model::loadProjectText (f, back).wasOk());
    CHECK (back == "{}");
    CHECK (! f.getSiblingFile ("song.bbz.saving").exists());
}

TEST_CASE ("a plain web project file opens as text", "[store]")
{
    TempDir t;
    const auto f = t.dir.getChildFile ("web.json");
    f.replaceWithText ("{\"bpm\":100}");
    juce::String back;
    REQUIRE (model::loadProjectText (f, back).wasOk());
    CHECK (back == "{\"bpm\":100}");
}

TEST_CASE ("backups skip unchanged projects and keep the newest", "[store]")
{
    TempDir t;
    model::Backups b (t.dir.getChildFile ("backups"));
    const auto demo = model::projectToJson (model::demo());
    CHECK (b.add (demo, 3, false));
    CHECK (! b.add (demo, 3, false)); // unchanged: an automatic one is skipped
    CHECK (b.add (demo, 3, true));    // a manual one is always made
    for (int i = 0; i < 4; ++i)
        CHECK (b.add (model::projectToJson (model::blank (16, 100 + i)), 3, false));
    const auto l = b.list();
    REQUIRE (l.size() == 3);
    CHECK (l[0].time > l[1].time);
    CHECK (l[0].file.loadFileAsString().contains ("103"));
    CHECK (l[0].channels > 0);
    CHECK (l[0].patterns > 0);
}

TEST_CASE ("a .bbz carries audio files beside the project", "[store]")
{
    TempDir t;
    const auto f = t.dir.getChildFile ("with audio.bbz");
    juce::MemoryBlock wav ("RIFF....WAVEdata", 16);
    REQUIRE (model::saveBbz (f, "{\"bpm\":90}", { { "audio/smabc.wav", wav }, { "audio/samples.json", juce::MemoryBlock ("{}", 2) } }).wasOk());
    juce::String json;
    std::vector<std::pair<juce::String, juce::MemoryBlock>> audio;
    REQUIRE (model::loadProjectText (f, json, &audio).wasOk());
    CHECK (json == "{\"bpm\":90}");
    REQUIRE (audio.size() == 2);
    CHECK (audio[0].first == "audio/smabc.wav");
    CHECK (audio[0].second == wav);
}
