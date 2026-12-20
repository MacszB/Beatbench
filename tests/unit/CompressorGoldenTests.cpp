#include "dsp/Compressor.h"

#include <juce_core/juce_core.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

// Chromium's DynamicsCompressorNode on a fixed test signal (decaying 60 Hz burst, a quiet
// 440 Hz tone, a loud 110 Hz tone that drops away), rendered in the browser with the
// audio.js glue and limiter settings and the defaults (tests/fixtures/dsp/compressor-*.f32).
// Compared after Chromium's start-up dip (see docs/DECISIONS.md).
namespace
{
std::vector<float> load (const char* name)
{
    juce::MemoryBlock data;
    juce::File (BB_FIXTURES_DIR).getChildFile ("dsp").getChildFile (juce::String ("compressor-") + name + ".f32").loadFileAsData (data);
    const auto* p = static_cast<const float*> (data.getData());
    return std::vector<float> (p, p + data.getSize() / sizeof (float));
}
} // namespace

TEST_CASE ("Compressor: matches Chromium's DynamicsCompressor sample for sample", "[dsp][comp][golden]")
{
    const auto input = load ("input");
    REQUIRE (input.size() == 88200);
    struct Setting { const char* name; float threshold, knee, ratio, attack, release; };
    for (const auto& s : { Setting { "glue", -16, 8, 2.5f, .012f, .2f }, Setting { "limiter", -1.5f, 0, 20, .002f, .08f },
                           Setting { "default", -24, 30, 12, .003f, .25f } })
    {
        const auto expected = load (s.name);
        bb::dsp::Compressor c;
        c.prepare (44100);
        c.threshold.setValue (s.threshold);
        c.knee.setValue (s.knee);
        c.ratio.setValue (s.ratio);
        c.attack.setValue (s.attack);
        c.release.setValue (s.release);
        auto y = input;
        const float* in[] = { input.data() };
        float* out[] = { y.data() };
        c.process (in, out, 1, static_cast<int> (y.size()));

        // From 0.6 s on: Chromium's detector starts at 0 and dips the gain for the first burst
        // (a defect we don't reproduce), after which both run the same.
        double worst = 0;
        size_t at = 0, first = y.size();
        for (size_t i = static_cast<size_t> (0.6 * 44100); i < y.size(); ++i)
        {
            const double d = std::abs (static_cast<double> (y[i]) - expected[i]);
            if (d > worst)
            {
                worst = d;
                at = i;
            }
            if (d > 1e-3 && first == y.size())
                first = i;
        }
        INFO (s.name << ": worst difference " << worst << " at sample " << at << " (" << at / 44100.0 << " s), first above 1e-3 at "
                     << first << "; got " << y[at] << ", Chromium " << expected[at]);
        CHECK (worst < 2e-3);
    }
}

#include "dsp/Biquad.h"
#include "dsp/Primitives.h"

TEST_CASE ("Delay loop: block processing equals a sample-by-sample feedback loop", "[dsp][delay]")
{
    // audio.js build(): dlyIn -> delay -> lowpass 3200 -> fb .38 -> delay; lowpass -> .7 out, with
    // the delay time gliding from 0 to 60/122 * .75. Reference: the same loop one sample at a time
    // (Chromium adds a 128-frame block on every feedback pass: a defect, not reproduced).
    const int n = 44100;
    std::vector<float> x (static_cast<size_t> (n), 0.0f);
    for (int i = 0; i < 400; ++i)
        x[static_cast<size_t> (882 + i)] = static_cast<float> (std::exp (-i / 60.0) * std::sin (2 * 3.14159265358979 * 90 * i / 44100));

    const auto makeDelay = [] { bb::dsp::Delay d (2.0); d.prepare (44100, 1); d.setMinimumDelay (128 / 44100.0);
                                d.delayTime.setTargetAtTime (static_cast<float> (60.0 / 122 * .75), 0, .05); return d; };
    const auto makeLp = [] { bb::dsp::Biquad b; b.setType (bb::dsp::Biquad::Type::lowpass); b.frequency.setValue (3200); b.Q.setValue (.7f);
                             b.prepare (44100); return b; };

    // blocks, as the mixer runs it
    auto delay = makeDelay();
    auto lp = makeLp();
    std::vector<float> y (static_cast<size_t> (n));
    float d[128], w[128];
    for (int off = 0; off < n; off += 128)
    {
        const int m = std::min (128, n - off);
        float* dp[] = { d };
        delay.read (dp, 1, m);
        lp.process (dp, dp, 1, m);
        for (int i = 0; i < m; ++i)
        {
            w[i] = x[static_cast<size_t> (off + i)] + d[i] * .38f;
            y[static_cast<size_t> (off + i)] = d[i] * .7f;
        }
        const float* wp[] = { w };
        delay.write (wp, 1, m);
    }

    // one sample at a time
    auto delay1 = makeDelay();
    auto lp1 = makeLp();
    double worst = 0;
    for (int i = 0; i < n; ++i)
    {
        float s = 0;
        float* sp[] = { &s };
        delay1.read (sp, 1, 1);
        lp1.process (sp, sp, 1, 1);
        const float in = x[static_cast<size_t> (i)] + s * .38f;
        const float* ip[] = { &in };
        delay1.write (ip, 1, 1);
        worst = std::max (worst, std::abs (static_cast<double> (s * .7f) - y[static_cast<size_t> (i)]));
    }
    CHECK (worst < 1e-6);
}