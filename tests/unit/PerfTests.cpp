#include "dsp/Oscillator.h"
#include "engine/SongRender.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <numeric>

using namespace bb;

// The performance pass (plan Phase 8): the demo song rendered quantum by quantum at 48 kHz. Live
// playback renders the same quanta ahead of the device on its own thread, so each one has to finish
// well inside its 128 samples (2.67 ms) for small device buffers (64 samples) to play cleanly.
TEST_CASE ("Performance: the demo renders each quantum well inside real time", "[perf][slow]")
{
    // as the live player does when it starts: the basic wavetables at the rate first
    for (auto t : { dsp::PeriodicWave::Basic::sine, dsp::PeriodicWave::Basic::square, dsp::PeriodicWave::Basic::sawtooth, dsp::PeriodicWave::Basic::triangle })
        dsp::PeriodicWave::basic (t, 48000);
    std::vector<float> ms, build;
    engine::SongRenderOptions o;
    o.sampleRate = 48000;
    o.quantumMs = &ms;
    o.buildMs = &build;
    const auto r = engine::renderSong (model::demo(), o);
    REQUIRE (ms.size() > 1000);
    auto sorted = ms;
    std::sort (sorted.begin(), sorted.end());
    const double avg = std::accumulate (ms.begin(), ms.end(), 0.0) / static_cast<double> (ms.size());
    const double p99 = sorted[sorted.size() * 99 / 100], worst = sorted.back();
    const double budget = 128 * 1000.0 / 48000;
    WARN ("quanta " << ms.size() << ", average " << avg << " ms, 99% under " << p99 << " ms, worst " << worst << " ms, budget " << budget << " ms; "
                    << r.voicesPlayed << " voices");
    juce::String over;
    for (size_t i = 0; i < ms.size(); ++i)
        if (ms[i] > budget)
            over << "#" << static_cast<int> (i) << " (" << juce::String (ms[i], 2) << " ms, voices made in " << juce::String (build[i], 2) << ") ";
    WARN ("over the budget: " << (over.isEmpty() ? juce::String ("none") : over));
    CHECK (avg < budget * .5);
    CHECK (p99 < budget * .8);
}
