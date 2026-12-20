#include "dsp/Compressor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
constexpr double sr = 48000.0;
constexpr double pi = 3.14159265358979323846;

struct Setting { float threshold, knee, ratio, attack, release; };
constexpr Setting glue { -16, 8, 2.5f, 0.012f, 0.2f };    // audio.js master glue
constexpr Setting limiter { -1.5f, 0, 20, 0.002f, 0.08f }; // audio.js master limiter

void apply (bb::dsp::Compressor& c, const Setting& s)
{
    c.threshold.setValue (s.threshold);
    c.knee.setValue (s.knee);
    c.ratio.setValue (s.ratio);
    c.attack.setValue (s.attack);
    c.release.setValue (s.release);
}

// Peak of the output's last quarter for a steady sine of amplitude `a`.
float settledPeak (bb::dsp::Compressor& c, float a, int n = 96000)
{
    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = static_cast<float> (a * std::sin (2 * pi * 220 * i / sr));
    const float* in[] = { x.data() };
    float* out[] = { x.data() };
    c.process (in, out, 1, n);
    float peak = 0;
    for (int i = n * 3 / 4; i < n; ++i)
        peak = std::max (peak, std::abs (x[static_cast<size_t> (i)]));
    return peak;
}
} // namespace

TEST_CASE ("Compressor: the knee is solved so the slope after it is 1/ratio", "[dsp][comp]")
{
    for (const auto& s : { glue, limiter, Setting { -24, 30, 12, 0.003f, 0.25f } })
    {
        bb::dsp::Compressor c;
        c.setStaticCurve (s.threshold, s.knee, s.ratio);
        const float kneeEnd = std::pow (10.0f, (s.threshold + s.knee) / 20);
        if (s.knee > 0)
            CHECK (c.slopeAt (kneeEnd) == Catch::Approx (1 / s.ratio).epsilon (0.02));
        // continuous at the end of the knee
        CHECK (c.saturate (kneeEnd * 0.9999f) == Catch::Approx (c.saturate (kneeEnd * 1.0001f)).epsilon (1e-3));
        // linear below the threshold
        const float below = std::pow (10.0f, (s.threshold - 6) / 20);
        CHECK (c.saturate (below) == Catch::Approx (below));
    }
}

TEST_CASE ("Compressor: quiet signals get the makeup gain after the 6 ms look-ahead", "[dsp][comp]")
{
    bb::dsp::Compressor c;
    c.prepare (sr);
    apply (c, glue);
    // Chromium's detector starts at 0, so the gain dips at start-up: settle on silence first.
    std::vector<float> x (96000, 0.0f), y (96000);
    const float* in[] = { x.data() };
    float* out[] = { y.data() };
    c.process (in, out, 1, 96000);
    x[0] = 0.001f; // an impulse far below the threshold
    c.process (in, out, 1, 2048);
    const int preDelay = static_cast<int> (0.006 * sr); // 288
    CHECK (y[static_cast<size_t> (preDelay - 1)] == 0.0f);
    const float makeup = std::pow (1.0f / c.saturate (1.0f), 0.6f);
    CHECK (y[static_cast<size_t> (preDelay)] == Catch::Approx (0.001f * makeup).epsilon (1e-3));
}

TEST_CASE ("Compressor: a loud steady tone settles at the curve's gain", "[dsp][comp]")
{
    for (const auto& s : { glue, limiter })
    {
        bb::dsp::Compressor c;
        c.prepare (sr);
        apply (c, s);
        const float peak = settledPeak (c, 1.0f);
        const float makeup = std::pow (1.0f / c.saturate (1.0f), 0.6f);
        // the detector releases between peaks (2.5 ms), so the gain sits a little above the curve's
        CHECK (peak >= makeup * c.saturate (1.0f) * 0.99f);
        CHECK (peak <= makeup * c.saturate (1.0f) * 1.08f);
        CHECK (c.reduction() < -0.5f);
    }
}
