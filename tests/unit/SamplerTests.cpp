#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerVoice.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

namespace
{
struct TempStore
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-sampler-test", "");
    sampler::SampleStore store { dir };
    ~TempStore() { dir.deleteRecursively(); }
};

std::vector<float> tone (int n, double f, double sr)
{
    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = .5f * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * f * i / sr));
    return x;
}

// every graph of the note, each into its own buffer, for `samples` samples from time 0
std::vector<std::vector<float>> render (sampler::SamplerNote& n, int samples)
{
    std::vector<std::vector<float>> out;
    for (auto& g : n.graphs)
    {
        std::vector<float> y (static_cast<size_t> (samples), 0.0f);
        for (int i = 0; i < samples; i += dsp::quantum)
            g->process (y.data() + i, std::min (dsp::quantum, samples - i));
        out.push_back (std::move (y));
    }
    return out;
}

int lastSound (const std::vector<float>& y)
{
    for (int i = static_cast<int> (y.size()); --i >= 0;)
        if (std::abs (y[static_cast<size_t> (i)]) > 1e-5f)
            return i;
    return -1;
}

const double velGain85 = (.3 + .7 * .85) / .93;
} // namespace

TEST_CASE ("a sampler note at its root plays the sample as it is", "[sampler]")
{
    TempStore t;
    const auto x = tone (24000, 441, 48000);
    const auto sid = t.store.store ({ x }, 48000, "Tone");
    const auto ch = model::mkSampler (sid, "Tone");
    auto n = sampler::makeNote (ch, 0, std::nullopt, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    REQUIRE (n->graphs.size() == 1);
    CHECK (std::abs (n->end - .5) < 1e-9); // a one-shot plays to its end
    const auto y = render (*n, 26000)[0];
    // past the 1.5 ms fade-in and before the 3 ms fade-out, the sample times the velocity gain
    double worst = 0;
    const auto ints = sampler::SampleStore::toInt16 (x);
    for (int i = 200; i < 23800; ++i)
        worst = std::max (worst, std::abs (y[static_cast<size_t> (i)] - ints[static_cast<size_t> (i)] / 32768.0 * velGain85));
    CHECK (worst < 1e-5);
    CHECK (lastSound (y) < 24000);
}

TEST_CASE ("a sampler note an octave up plays twice as fast", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (24000, 441, 48000) }, 48000, "Tone");
    const auto ch = model::mkSampler (sid, "Tone");
    auto n = sampler::makeNote (ch, 0, 72.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    CHECK (n->rate == 2);
    const auto y = render (*n, 26000)[0];
    CHECK (std::abs (lastSound (y) - 12000) < 10);
}

TEST_CASE ("slices play on notes from the root up", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (24000, 441, 48000) }, 48000, "Tone");
    auto ch = model::mkSampler (sid, "Tone");
    auto smp = js::get (ch, "smp");
    auto sl = js::get (smp, "sl");
    js::set (sl, "on", true);
    js::set (sl, "pts", juce::Array<juce::var> { .25 });
    auto first = sampler::makeNote (ch, 0, 60.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    auto second = sampler::makeNote (ch, 0, 61.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (first.has_value());
    REQUIRE (second.has_value());
    CHECK (std::abs (first->b - .125) < 1e-9);
    CHECK (std::abs (second->a - .125) < 1e-9);
    CHECK (std::abs (second->end - .375) < 1e-9);
    CHECK (! sampler::makeNote (ch, 0, 62.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store).has_value());
}

TEST_CASE ("a stereo sample plays each side on its own", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (4800, 441, 48000), tone (4800, 882, 48000) }, 48000, "Two");
    auto n = sampler::makeNote (model::mkSampler (sid, "Two"), 0, std::nullopt, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    REQUIRE (n->graphs.size() == 2);
    const auto y = render (*n, 4800);
    CHECK (std::abs (y[0][1000] - y[1][1000]) > .01f);
}

TEST_CASE ("a looped note with the envelope holds, then releases", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (4800, 441, 48000) }, 48000, "Loop");
    auto ch = model::mkSampler (sid, "Loop");
    auto smp = js::get (ch, "smp");
    js::set (smp, "loop", true);
    js::set (js::get (smp, "env"), "on", true);
    js::set (js::get (smp, "env"), "r", .1);
    auto n = sampler::makeNote (ch, 0, std::nullopt, 1.0, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    CHECK (n->loop);
    CHECK (std::abs (n->end - 1.1) < 1e-9);
    const auto y = render (*n, 60000)[0];
    CHECK (std::abs (y[static_cast<size_t> (48000 * .8)]) + std::abs (y[static_cast<size_t> (48000 * .8) + 27]) > .05f); // still sounding long after the 0.1 s sample
    CHECK (lastSound (y) < 48000 * 1.1 + 10);
}

TEST_CASE ("a song with a sampler channel renders through the shared store", "[sampler]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-sampler-song", "");
    auto& store = sampler::SampleStore::shared();
    const auto before = store.folder();
    store.setFolder (dir);
    const auto sid = store.store ({ tone (9600, 441, 48000) }, 48000, "Hit");
    auto S = model::blank (16, 120);
    auto c = model::mkSampler (sid, "Hit");
    js::get (S, "channels").getArray()->add (c);
    auto p = model::curPat (S);
    auto cell = model::cell (p, js::get (c, "id").toString());
    auto* steps = js::get (cell, "steps").getArray();
    REQUIRE (steps != nullptr);
    steps->set (0, 1);
    steps->set (8, 1);
    js::set (S, "mode", "pat");
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.sampleRate = 48000;
    o.tail = false;
    const auto r = engine::renderSong (S, o);
    float peak = 0;
    for (auto v : r.left)
        peak = std::max (peak, std::abs (v));
    CHECK (r.voicesPlayed >= 2);
    CHECK (peak > .05f);
    store.setFolder (before);
    dir.deleteRecursively();
}

#include "sampler/Stretch.h"

TEST_CASE ("a stretch keeps the pitch and changes the length", "[sampler]")
{
    const double sr = 44100;
    const auto x = tone (44100, 440, sr);
    const auto y = sampler::StretchCache::stretch ({ &x }, 2, sr);
    REQUIRE (y.size() == 1);
    CHECK (y[0].size() == 88200);
    // count upward zero crossings over the middle second: about 440
    int crossings = 0;
    for (size_t i = 22051; i < 66150; ++i)
        crossings += (y[0][i - 1] <= 0 && y[0][i] > 0) ? 1 : 0;
    CHECK (std::abs (crossings - 440) <= 6);
}

TEST_CASE ("a sample fitted to the tempo is stretched to the beats", "[sampler]")
{
    TempStore t;
    // 1.5 s fitted to 4 beats at 120 BPM: 2 s
    const auto sid = t.store.store ({ tone (66150, 441, 44100) }, 44100, "Loop");
    auto ch = model::mkSampler (sid, "Loop");
    auto smp = js::get (ch, "smp");
    js::set (js::get (smp, "fit"), "beats", 4);
    auto first = sampler::smpPlay (ch, 120, t.store);
    REQUIRE (first.has_value());
    // while the stretch is made, the sample stands in, sped down to fit
    CHECK (std::abs (first->D - 1.5) < 1e-6);
    CHECK (std::abs (first->rate0 - 1.5 / 2) < 1e-3);
    sampler::StretchCache::shared().waitForAll();
    auto ready = sampler::smpPlay (ch, 120, t.store);
    REQUIRE (ready.has_value());
    CHECK (std::abs (ready->D - 2) < .01);
    CHECK (std::abs (ready->rate0 - 1) < 1e-9);
    // resample mode needs no stretch: the speed fits it
    js::set (js::get (smp, "fit"), "mode", "resample");
    auto rs = sampler::smpPlay (ch, 120, t.store);
    CHECK (std::abs (rs->rate0 - .75) < 1e-9);
}
