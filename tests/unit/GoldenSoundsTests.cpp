#include "engine/RenderOne.h"
#include "engine/SongRender.h"
#include "io/Analysis.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <map>

// Golden checks against the web app's own renders in Chromium (tools/render-reference.html;
// measured with bb-cli golden-metrics into tests/fixtures/sounds/). The web app is the
// reference for how things are meant to sound, not for its browser's defects
// (docs/DECISIONS.md), so a few differences are deliberate and listed here.
namespace
{
// Sounds whose browser render is shaped by a Chromium defect we don't reproduce, with the reason
// (tests/fixtures/sounds/deliberate-differences.json; docs/ENGINES.md lists them too).
std::map<juce::String, juce::String> deliberateDifferences()
{
    std::map<juce::String, juce::String> m;
    const auto doc = juce::JSON::parse (juce::File (BB_FIXTURES_DIR).getChildFile ("sounds/deliberate-differences.json"));
    if (auto* o = doc["sounds"].getDynamicObject())
        for (auto& p : o->getProperties())
            m[p.name.toString()] = p.value.toString();
    return m;
}

// One sound against its reference: strict, or for a deliberate difference the same loudness and length.
void checkSound (const juce::String& id, const bb::io::SoundMetrics& ref, const std::map<juce::String, juce::String>& deliberate)
{
    std::vector<bb::io::SoundMetrics> runs;
    for (int run = 1; run <= ref.runs; ++run)
    {
        bb::engine::RenderOneOptions o;
        o.sampleRate = ref.sampleRate;
        o.seed = static_cast<unsigned> (run);
        const auto x = bb::engine::renderOne (id, o);
        runs.push_back (bb::io::analyse (x.data(), static_cast<int> (x.size()), ref.sampleRate));
    }
    const auto c = bb::io::compare (bb::io::average (runs), ref);
    INFO (id << ": " << c.summary());
    if (const auto d = deliberate.find (id); d != deliberate.end())
    {
        INFO ("deliberately different: " << d->second);
        CHECK (std::abs (c.energyDiffDb) < 5.0);
        CHECK (c.tailError < .1);
    }
    else
    {
        CHECK (c.ok); // 5 ms loudness within 1.5 dB, centroid 10%, tail 5%
    }
}
} // namespace

TEST_CASE ("Golden check: the 14 legacy sounds sound like the web app's", "[engine][golden][slow]")
{
    const auto file = juce::File (BB_FIXTURES_DIR).getChildFile ("sounds/legacy-44100.json");
    const auto reference = juce::JSON::parse (file);
    auto* refs = reference.getDynamicObject();
    REQUIRE (refs != nullptr);
    REQUIRE (refs->getProperties().size() == 14);

    const auto deliberate = deliberateDifferences();
    for (auto& p : refs->getProperties())
    {
        const auto id = p.name.toString();
        const auto ref = bb::io::SoundMetrics::fromVar (p.value);
        // the legacy fixture averages 24 unseeded browser runs: compare the deliberate ones loosely too
        checkSound (id, ref, deliberate);
    }
}

TEST_CASE ("Golden check: all 488 library sounds sound like the web app's", "[engine][golden][slow]")
{
    // The browser's renderOne of every sound with Math.random seeded (seed 1), so noise matches.
    const auto reference = juce::JSON::parse (juce::File (BB_FIXTURES_DIR).getChildFile ("sounds/all-44100-seed1.json"));
    auto* refs = reference.getDynamicObject();
    REQUIRE (refs != nullptr);
    REQUIRE (refs->getProperties().size() == 488);
    const auto deliberate = deliberateDifferences();
    for (auto& p : refs->getProperties())
        checkSound (p.name.toString(), bb::io::SoundMetrics::fromVar (p.value), deliberate);
}
TEST_CASE ("Golden check: the demo song renders like the web app's export", "[engine][golden][song]")
{
    // The browser's A.render of the demo song with Math.random seeded (mulberry32, seed 7), so the
    // reverb impulse, noise and offsets match ours. Differences left: the deliberate ones (bass
    // attacks, delay echoes no longer a block late per feedback pass, no compressor start-up dip)
    // and attacks moving across 5 ms window edges, so the envelope test is a share of windows.
    const auto dir = juce::File (BB_FIXTURES_DIR).getChildFile ("sounds");
    const auto reference = juce::JSON::parse (dir.getChildFile ("demo-song-seed7-44100.json"));
    bb::model::ProjectFile project;
    REQUIRE (bb::model::readProjectText (dir.getChildFile ("demo-song-seed7-project.json").loadFileAsString(), project).wasOk());

    bb::engine::SongRenderOptions o;
    o.seed = 7;
    const auto r = bb::engine::renderSong (project.project, o);
    CHECK (r.voicesPlayed == 168);
    for (const auto* side : { "demo-L", "demo-R" })
    {
        const auto ref = bb::io::SoundMetrics::fromVar (reference[side]);
        const auto& x = juce::String (side).endsWith ("L") ? r.left : r.right;
        const auto c = bb::io::compare (bb::io::analyse (x.data(), static_cast<int> (x.size()), ref.sampleRate), ref);
        INFO (side << ": " << c.summary());
        CHECK (std::abs (c.energyDiffDb) < .5);
        CHECK (c.centroidError < .05);
        CHECK (c.tailError < .05);
        CHECK (c.windowsWithin > .9);
    }
}
