#include "engine/Mixer.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "plugins/PluginScan.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

namespace js = bb::js;

TEST_CASE ("VST3: an effect slot, and every strip kept in time with it", "[plugins]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto file = juce::File (BB_TEST_PLUGINS_DIR).getChildFile ("bb-test-gain_artefacts/Release/VST3/BB Test Gain.vst3");
    const auto scan = bb::plugins::scanInHelper (juce::File (BB_PLUGIN_SCAN_EXE), file.getFullPathName());
    REQUIRE (scan.found.size() == 1);
    const double sr = 48000;
    juce::VST3PluginFormat fmt;
    juce::String err;
    auto inst = fmt.createInstanceFromDescription (scan.found[0], sr, 128, err);
    REQUIRE (inst != nullptr);
    inst->enableAllBuses();
    inst->prepareToPlay (sr, 128);
    inst->getParameters()[0]->setValueNotifyingHost (.125f); // Gain .25 of 0..2: the effect halves the level
    auto gain = std::make_shared<bb::engine::PluginFx> (std::move (inst));
    CHECK (gain->latency() == 64);

    // two channels, no sends: A has the effect, B has none
    auto S = bb::model::demo();
    juce::Array<juce::var> chans;
    for (auto id : { "A", "B" })
    {
        auto c = bb::model::mkSampler ({}, id);
        js::set (c, "id", id);
        js::set (c, "rev", 0.0);
        js::set (c, "dly", 0.0);
        js::set (c, "vol", 1.0);
        chans.add (c);
    }
    js::set (S, "channels", chans);
    bb::dsp::JsRandom rnd (1);
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, rnd);
    mixer.bypassDynamics = true;
    mixer.sync (S, 0, false);
    auto chains = std::make_shared<bb::engine::FxChains>();
    (*chains)["A"].slots.push_back (gain);
    mixer.setFx (chains);
    {
        // let the strips' gains settle (they glide to their values over a few milliseconds)
        std::vector<float> l (128), r (128);
        float* out[] = { l.data(), r.data() };
        for (int q = 0; q < 100; ++q)
            mixer.process (out, 128);
    }

    // a click into each strip at sample 10; where does it come out?
    const auto run = [&] (float a, float b)
    {
        std::vector<float> l (1024), r (1024);
        for (int q = 0; q < 8; ++q)
        {
            if (q == 2) // (after the gains have settled)
            {
                mixer.strip ("A").input.l[10] = mixer.strip ("A").input.r[10] = a;
                mixer.strip ("B").input.l[10] = mixer.strip ("B").input.r[10] = b;
            }
            float* out[] = { l.data() + q * 128, r.data() + q * 128 };
            mixer.process (out, 128);
        }
        return l;
    };
    // A alone: delayed 64 by its effect, at half level
    auto a = run (1, 0);
    CHECK (mixer.fxLatency() == 64);
    const auto at = [] (const std::vector<float>& x)
    {
        int k = 0;
        for (int i = 1; i < (int) x.size(); ++i)
            if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) k]))
                k = i;
        return k;
    };
    CHECK (at (a) == 256 + 10 + 64);
    const float halfLevel = std::abs (a[(size_t) at (a)]);
    // B alone: no effect, but held back 64 too, so the two stay together
    auto b = run (0, 1);
    CHECK (at (b) == 256 + 10 + 64);
    CHECK (std::abs (b[(size_t) at (b)]) == Catch::Approx (2 * halfLevel).margin (.02));
    // bypassed: the same place (its latency is kept), the full level
    gain->bypass = true;
    auto c = run (1, 0);
    CHECK (at (c) == 256 + 10 + 64);
    CHECK (std::abs (c[(size_t) at (c)]) == Catch::Approx (2 * halfLevel).margin (.02));
}
