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
// Sounds whose browser render is shaped by a Chromium defect we don't reproduce: oscillators
// read their parameters from the wrong frame in their start block, up to 64 frames late.
const std::map<juce::String, const char*> deliberate {
    { "bass", "its octave-down square starts an octave high for the first frames in Chromium (attack only)" },
    { "keys", "Chromium applies its FM late by an amount that depends on the start position, so its timbre varies; ours does not" },
};
} // namespace

TEST_CASE ("Golden check: the 14 legacy sounds sound like the web app's", "[engine][golden]")
{
    const auto file = juce::File (BB_FIXTURES_DIR).getChildFile ("sounds/legacy-44100.json");
    const auto reference = juce::JSON::parse (file);
    auto* refs = reference.getDynamicObject();
    REQUIRE (refs != nullptr);
    REQUIRE (refs->getProperties().size() == 14);

    for (auto& p : refs->getProperties())
    {
        const auto id = p.name.toString();
        const auto ref = bb::io::SoundMetrics::fromVar (p.value);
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
            // A deliberate difference (see above): same loudness, length and mostly the same envelope.
            INFO ("deliberately different: " << d->second);
            CHECK (std::abs (c.energyDiffDb) < 1.0);
            CHECK (c.tailError < .05);
            CHECK (c.windowsWithin > .9);
        }
        else
        {
            CHECK (c.ok); // 5 ms loudness within 1.5 dB, centroid 10%, tail 5%
        }
    }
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
