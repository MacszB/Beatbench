#include "engine/RenderOne.h"
#include "io/Analysis.h"

#include <catch2/catch_test_macros.hpp>

// The golden check (plan: 5 ms loudness within 1.5 dB, centroid 10%, tail 5%) against
// metrics of the web app's own renders in Chromium (tools/render-reference.html, 24 runs
// per sound, measured by bb-cli golden-metrics into tests/fixtures/sounds/).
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
        CHECK (c.ok);
    }
}
