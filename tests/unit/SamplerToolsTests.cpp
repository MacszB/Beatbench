#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerTools.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

namespace
{
struct TempStore
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-tools-test", "");
    sampler::SampleStore store { dir };
    ~TempStore() { dir.deleteRecursively(); }
};
} // namespace

TEST_CASE ("the root note of a sung or played tone is found", "[samplertools]")
{
    TempStore t;
    // A3 (220 Hz) a little sharp: 220 * 2^(20/1200), with a few harmonics, 1 s
    const double f = 220 * std::pow (2.0, 20 / 1200.0), sr = 44100;
    std::vector<float> x (44100);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double ph = 2 * juce::MathConstants<double>::pi * f * static_cast<double> (i) / sr;
        x[i] = static_cast<float> (.4 * std::sin (ph) + .15 * std::sin (2 * ph) + .08 * std::sin (3 * ph));
    }
    auto s = t.store.find (t.store.store ({ x }, sr, "A3"));
    REQUIRE (s != nullptr);
    const auto r = sampler::detectRoot (*s, 0, 1);
    REQUIRE (r.has_value());
    CHECK (r->root == 57);
    CHECK (r->fine == -20); // 20 cents sharp: fine tune brings it down
    CHECK (r->conf > .3);
}

TEST_CASE ("silence is trimmed and hits are found", "[samplertools]")
{
    TempStore t;
    const double sr = 44100;
    std::vector<float> x (static_cast<size_t> (sr * 2), 0.0f);
    // four decaying noise hits at .25, .75, 1.25 and 1.5 s
    juce::Random rnd (7);
    for (double at : { .25, .75, 1.25, 1.5 })
        for (int i = 0; i < 4000; ++i)
            x[static_cast<size_t> (at * sr) + static_cast<size_t> (i)] = (rnd.nextFloat() * 2 - 1) * .6f * std::exp (-i / 900.0f);
    auto s = t.store.find (t.store.store ({ x }, sr, "Hits"));
    REQUIRE (s != nullptr);
    const auto b = sampler::soundBounds (*s);
    REQUIRE (b.has_value());
    CHECK (std::abs (b->first - .125) < .01);
    CHECK (std::abs (b->second - (1.5 + 4000 / 44100.0 + .015) / 2) < .002); // the last hit's tail, then 15 ms
    const auto hits = sampler::onsets (*s, 0, 1);
    REQUIRE (hits.size() == 4);
    CHECK (std::abs (hits[0] - .125) < .005);
    CHECK (std::abs (hits[1] - .375) < .005);
    CHECK (std::abs (hits[2] - .625) < .005);
    CHECK (std::abs (hits[3] - .75) < .005);

    auto ch = model::mkSampler (s->sid, "Hits");
    auto smp = js::get (ch, "smp");
    js::set (js::get (smp, "sl"), "on", true);
    js::set (js::get (smp, "sl"), "by", "equal");
    js::set (js::get (smp, "sl"), "n", 4);
    CHECK (sampler::autoSlice (smp, 120, t.store).size() == 3);
    js::set (js::get (smp, "sl"), "by", "beats");
    js::set (js::get (smp, "sl"), "div", 1);
    CHECK (sampler::autoSlice (smp, 120, t.store).size() == 3); // 2 s at 120 BPM: four beats
    js::set (js::get (smp, "sl"), "by", "trans");
    CHECK (sampler::autoSlice (smp, 120, t.store).size() == 4);

    // the slices into a pattern: notes from the root up, in time
    auto S = model::blank (16, 120);
    js::get (S, "channels").getArray()->add (ch);
    CHECK (sampler::slicePattern (S, ch, t.store) == 5);
    const auto notes = js::get (model::cell (model::curPat (S), js::get (ch, "id").toString()), "notes");
    REQUIRE (notes.size() == 5);
    CHECK (static_cast<int> (notes[2]["p"]) == 62);
    CHECK (std::abs (static_cast<double> (notes[2]["s"]) - 6) < .1); // .375 of 2 s = .75 s = 6 steps at 120 BPM (backed up to just before the hit)
}
