#include "dsp/Primitives.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
constexpr double sr = 48000.0;
constexpr double pi = 3.14159265358979323846;
} // namespace

TEST_CASE ("StereoPanner: the spec's equal-power rules", "[dsp][panner]")
{
    bb::dsp::StereoPanner p;
    p.prepare (sr);
    float one[] = { 1.0f }, l[1], r[1];
    const float* monoIn[] = { one };
    float* out[] = { l, r };

    p.pan.setValue (0);
    p.process (monoIn, 1, out, 1);
    CHECK (l[0] == Catch::Approx (std::sqrt (0.5)));
    CHECK (r[0] == Catch::Approx (std::sqrt (0.5)));
    p.pan.setValue (-1);
    p.process (monoIn, 1, out, 1);
    CHECK (l[0] == Catch::Approx (1.0));
    CHECK (r[0] == Catch::Approx (0.0).margin (1e-7));

    float sl[] = { 0.5f }, sr2[] = { 0.25f };
    const float* stereoIn[] = { sl, sr2 };
    p.pan.setValue (0); // centre: stereo passes unchanged
    p.process (stereoIn, 2, out, 1);
    CHECK (l[0] == Catch::Approx (0.5).margin (1e-7));
    CHECK (r[0] == Catch::Approx (0.25).margin (1e-7));
    p.pan.setValue (1); // hard right: left folds into right
    p.process (stereoIn, 2, out, 1);
    CHECK (l[0] == Catch::Approx (0.0).margin (1e-7));
    CHECK (r[0] == Catch::Approx (0.75));
    p.pan.setValue (-0.5f);
    p.process (stereoIn, 2, out, 1);
    CHECK (l[0] == Catch::Approx (0.5 + 0.25 * std::cos (0.5 * pi / 2)));
    CHECK (r[0] == Catch::Approx (0.25 * std::sin (0.5 * pi / 2)));
}

TEST_CASE ("Delay: whole and fractional delays", "[dsp][delay]")
{
    bb::dsp::Delay d (2.0);
    d.prepare (sr, 1);
    std::vector<float> x (400, 0.0f), y (400);
    x[0] = 1.0f;
    const float* in[] = { x.data() };
    float* out[] = { y.data() };

    d.delayTime.setValue (static_cast<float> (100 / sr));
    d.process (in, out, 1, 400);
    CHECK (y[100] == Catch::Approx (1.0).margin (1e-6));
    CHECK (y[99] == Catch::Approx (0.0).margin (1e-6));

    d.reset();
    d.delayTime.setValue (static_cast<float> (10.5 / sr));
    d.process (in, out, 1, 400);
    CHECK (y[10] == Catch::Approx (0.5).margin (1e-4));
    CHECK (y[11] == Catch::Approx (0.5).margin (1e-4));

    d.reset();
    d.delayTime.setValue (0);
    d.process (in, out, 1, 400);
    CHECK (y[0] == 1.0f); // zero delay passes straight through
}

TEST_CASE ("WaveShaper: the spec's curve lookup", "[dsp][shaper]")
{
    const float c[] = { -1.0f, 0.0f, 1.0f };
    using bb::dsp::WaveShaper;
    CHECK (WaveShaper::shape (c, 3, 0.5f) == Catch::Approx (0.5));
    CHECK (WaveShaper::shape (c, 3, -2.0f) == -1.0f);
    CHECK (WaveShaper::shape (c, 3, 2.0f) == 1.0f);
    const float sq[] = { 1.0f, 0.0f, 1.0f, 4.0f };
    CHECK (WaveShaper::shape (sq, 4, 0.0f) == Catch::Approx (0.5)); // v = 1.5: between 0 and 1
}

TEST_CASE ("WaveShaper: oversampling delays like Chromium and keeps the signal", "[dsp][shaper]")
{
    const float identity[] = { -1.0f, 1.0f };
    for (auto [mode, latency] : { std::pair { bb::dsp::WaveShaper::Oversample::x2, 128 }, std::pair { bb::dsp::WaveShaper::Oversample::x4, 192 } })
    {
        INFO ("latency " << latency);
        bb::dsp::WaveShaper w;
        w.setCurve (identity, 2);
        w.setOversample (mode);
        const int n = 4096;
        std::vector<float> x (n), y (n);
        for (int i = 0; i < n; ++i)
            x[static_cast<size_t> (i)] = static_cast<float> (0.8 * std::sin (2 * pi * 1000 * i / sr));
        const float* in[] = { x.data() };
        float* out[] = { y.data() };
        w.process (in, out, 1, n);
        double worst = 0;
        for (int i = 1024; i < n; ++i)
            worst = std::max (worst, std::abs (y[static_cast<size_t> (i)] - 0.8 * std::sin (2 * pi * 1000 * (i - latency) / sr)));
        CHECK (worst < 2e-3);
    }
}

TEST_CASE ("Gain multiplies by its automated value", "[dsp]")
{
    bb::dsp::Gain g;
    g.prepare (sr);
    g.gain.setValueAtTime (0.5f, 0);
    g.gain.linearRampToValueAtTime (1.0f, 2 / sr);
    float x[] = { 1, 1, 1, 1 }, y[4];
    const float* in[] = { x };
    float* out[] = { y };
    g.process (in, out, 1, 4);
    CHECK (y[0] == 0.5f);
    CHECK (y[1] == Catch::Approx (0.75));
    CHECK (y[3] == 1.0f);
}
