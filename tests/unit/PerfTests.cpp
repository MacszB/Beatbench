#include "dsp/Oscillator.h"
#include "engine/SongRender.h"
#include "engine/Profile.h"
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
    engine::prof::on = true;
    std::fill (std::begin (engine::prof::ms), std::end (engine::prof::ms), 0.0);
    const auto r = engine::renderSong (model::demo(), o);
    engine::prof::on = false;
    {
        juce::String parts;
        double total = 0;
        for (double v : engine::prof::ms)
            total += v;
        for (int k = 0; k < engine::prof::count; ++k)
            parts << engine::prof::names[k] << " " << juce::roundToInt (engine::prof::ms[k] / total * 100) << "%, ";
        WARN ("where the time goes: " << parts << "(" << total << " ms in all)");
    }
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

#include "dsp/Convolver.h"

// Where the engine's time goes: the master reverb alone (a 2.6 s stereo impulse response, as the mixer's)
TEST_CASE ("Performance: the reverb's share of a quantum", "[perf][slow]")
{
    dsp::Convolver c;
    juce::Random rng (7);
    std::vector<std::vector<float>> ir (2, std::vector<float> (static_cast<size_t> (48000 * 2.6)));
    for (auto& ch : ir)
        for (size_t i = 0; i < ch.size(); ++i)
            ch[i] = (rng.nextFloat() * 2 - 1) * static_cast<float> (std::exp (-3.0 * i / ch.size()));
    c.setImpulseResponse (ir, 48000, true);
    float l[128], r[128], ol[128], orr[128];
    const float* in[] { l, r };
    float* out[] { ol, orr };
    for (int i = 0; i < 128; ++i)
        l[i] = r[i] = rng.nextFloat() - .5f;
    const int n = 3000;
    const auto t0 = juce::Time::getHighResolutionTicks();
    for (int k = 0; k < n; ++k)
        c.process (in, out, 2, 128);
    const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000 / n;
    WARN ("reverb: " << ms << " ms per quantum of " << 128 * 1000.0 / 48000 << " ms (" << juce::roundToInt (ms / (128 * 1000.0 / 48000) * 100) << "% of real time)");
    CHECK (ms > 0);
}
