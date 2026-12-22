#include "dsp/Convolver.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

TEST_CASE ("Convolver: matches direct convolution with zero latency", "[dsp][conv]")
{
    // A 700-sample IR (several partitions), not normalised
    std::vector<float> ir (700);
    for (size_t i = 0; i < ir.size(); ++i)
        ir[i] = static_cast<float> (std::sin (0.05 * static_cast<double> (i)) * std::exp (-0.004 * static_cast<double> (i)));
    bb::dsp::Convolver c;
    c.setImpulseResponse ({ ir }, 48000, false);

    const int n = 1280;
    std::vector<float> x (n), y (n);
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = static_cast<float> (((i * 7919) % 200) / 100.0 - 1.0);
    const float* in[] = { x.data() };
    float* out[] = { y.data() };
    c.process (in, out, 1, n);

    for (int i = 0; i < n; ++i)
    {
        double expected = 0;
        for (int k = 0; k <= i && k < static_cast<int> (ir.size()); ++k)
            expected += static_cast<double> (ir[static_cast<size_t> (k)]) * x[static_cast<size_t> (i - k)];
        REQUIRE (y[static_cast<size_t> (i)] == Catch::Approx (expected).margin (1e-4));
    }
}

TEST_CASE ("Convolver: Chromium's normalisation", "[dsp][conv]")
{
    std::vector<std::vector<float>> ir { std::vector<float> (1000, 0.5f), std::vector<float> (1000, 0.5f) };
    // power = rms = 0.5; scale = 1/0.5 * 10^(-58/20) * 44100/48000
    const float expected = 2.0f * std::pow (10.0f, -2.9f) * 44100.0f / 48000.0f;
    CHECK (bb::dsp::Convolver::normalizationScale (ir, 48000) == Catch::Approx (expected));

    bb::dsp::Convolver c;
    c.setImpulseResponse (ir, 48000, true);
    std::vector<float> l (128, 0.0f), r (128, 0.0f);
    l[0] = 1.0f;
    float* io[] = { l.data(), r.data() };
    c.process (io, io, 2, 128);
    CHECK (l[5] == Catch::Approx (0.5f * expected).epsilon (1e-4));
    CHECK (r[5] == Catch::Approx (0.0f).margin (1e-6)); // stereo IR: each channel its own
}

TEST_CASE ("Convolver: odd block sizes run with one block of latency", "[dsp][conv]")
{
    bb::dsp::Convolver c;
    c.setImpulseResponse ({ std::vector<float> { 1.0f } }, 48000, false);
    std::vector<float> x (300, 0.0f), y (300);
    x[0] = 1.0f;
    for (int offset = 0; offset < 300; offset += 100)
    {
        const float* in[] = { x.data() + offset };
        float* out[] = { y.data() + offset };
        c.process (in, out, 1, 100);
    }
    CHECK (y[128] == Catch::Approx (1.0f));
    CHECK (y[0] == 0.0f);
}

TEST_CASE ("Convolver: a long response (head and spread-out tail) matches direct convolution", "[dsp][conv]")
{
    // longer than the head (2 x 2048 frames) by several tail partitions and a partial one, stereo
    for (const int irLength : { 4096, 4097, 9000, 13000 })
    {
        std::vector<std::vector<float>> ir (2, std::vector<float> (static_cast<size_t> (irLength)));
        for (size_t c = 0; c < 2; ++c)
            for (size_t i = 0; i < ir[c].size(); ++i)
                ir[c][i] = static_cast<float> (std::sin ((0.05 + 0.01 * static_cast<double> (c)) * static_cast<double> (i)) * std::exp (-0.0003 * static_cast<double> (i)));
        bb::dsp::Convolver conv;
        conv.setImpulseResponse (ir, 48000, false);

        const int n = 128 * 200; // 25600 frames: many tail blocks
        std::vector<float> x0 (n), x1 (n), y0 (n), y1 (n);
        for (int i = 0; i < n; ++i)
        {
            x0[static_cast<size_t> (i)] = static_cast<float> (((i * 7919) % 200) / 100.0 - 1.0);
            x1[static_cast<size_t> (i)] = i % 3000 == 0 ? 1.0f : 0.0f; // impulses: the response itself
        }
        const float* in[] = { x0.data(), x1.data() };
        float* out[] = { y0.data(), y1.data() };
        for (int off = 0; off < n; off += 128)
        {
            const float* i2[] = { in[0] + off, in[1] + off };
            float* o2[] = { out[0] + off, out[1] + off };
            conv.process (i2, o2, 2, 128);
        }

        double worst = 0;
        for (int c = 0; c < 2; ++c)
        {
            const auto& x = c == 0 ? x0 : x1;
            const auto& y = c == 0 ? y0 : y1;
            for (int i = 0; i < n; i += 7)
            {
                double expected = 0;
                for (int k = 0; k <= i && k < irLength; ++k)
                    expected += static_cast<double> (ir[static_cast<size_t> (c)][static_cast<size_t> (k)]) * x[static_cast<size_t> (i - k)];
                worst = std::max (worst, std::abs (y[static_cast<size_t> (i)] - expected));
            }
        }
        INFO ("IR length " << irLength);
        CHECK (worst < 1e-3);
    }
}
