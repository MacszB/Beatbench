#include "dsp/AutomatedParam.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <functional>
#include <vector>

// Expected values come from the Web Audio spec's formulas (section 1.6.3) at sample times.
namespace
{
constexpr double sr = 48000.0;

std::vector<float> render (bb::dsp::AutomatedParam& p, int n, int block = 128)
{
    std::vector<float> out (static_cast<size_t> (n));
    for (int i = 0; i < n; i += block)
        p.process (out.data() + i, std::min (block, n - i));
    return out;
}

void checkAgainst (const std::vector<float>& got, const std::function<double (double)>& expected, double tolerance = 1e-5)
{
    for (size_t i = 0; i < got.size(); ++i)
    {
        const double t = static_cast<double> (i) / sr;
        INFO ("sample " << i << " t=" << t);
        REQUIRE (got[i] == Catch::Approx (expected (t)).margin (tolerance));
    }
}
} // namespace

TEST_CASE ("AutomatedParam: no events gives the value", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.5f);
    p.prepare (sr);
    checkAgainst (render (p, 256), [] (double) { return 0.5; });
    p.setValue (0.25f);
    checkAgainst (render (p, 64), [] (double) { return 0.25; });
    CHECK (p.getValue() == 0.25f);
}

TEST_CASE ("AutomatedParam: setValueAtTime steps at the first sample at or after its time", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (1.0f, 100.0 / sr);
    p.setValueAtTime (2.0f, 200.5 / sr);
    checkAgainst (render (p, 400), [] (double t) { return t * sr >= 200.5 ? 2.0 : t * sr >= 100.0 - 1e-9 ? 1.0 : 0.0; });
}

TEST_CASE ("AutomatedParam: linear and exponential ramps", "[dsp][param]")
{
    const double t0 = 0.001, t1 = 0.011, t2 = 0.031;
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (0.2f, t0);
    p.linearRampToValueAtTime (1.0f, t1);
    p.exponentialRampToValueAtTime (0.001f, t2);
    checkAgainst (render (p, 2000), [=] (double t)
    {
        if (t < t0) return 0.0;
        if (t < t1) return 0.2 + (1.0 - 0.2) * (t - t0) / (t1 - t0);
        if (t < t2) return 1.0 * std::pow (0.001 / 1.0, (t - t1) / (t2 - t1));
        return 0.001;
    });
}

TEST_CASE ("AutomatedParam: exponential ramp from zero holds zero until its end", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (0.0f, 0.0);
    p.exponentialRampToValueAtTime (1.0f, 0.01);
    CHECK_FALSE (p.exponentialRampToValueAtTime (0.0f, 0.02)); // a RangeError in JavaScript
    checkAgainst (render (p, 1000), [] (double t) { return t < 0.01 ? 0.0 : 1.0; });
}

TEST_CASE ("AutomatedParam: setTargetAtTime approaches its target", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (1.0f);
    p.prepare (sr);
    p.setValueAtTime (0.8f, 0.002);
    p.setTargetAtTime (0.1f, 0.002, 0.005); // V0 is the setValue at the same time
    p.setTargetAtTime (0.6f, 0.02, 0.01);   // V0 is where the first one got to
    const auto first = [] (double t) { return 0.1 + (0.8 - 0.1) * std::exp (-(t - 0.002) / 0.005); };
    checkAgainst (render (p, 3000), [&] (double t)
    {
        if (t < 0.002) return 1.0;
        if (t < 0.02) return first (t);
        return 0.6 + (first (0.02) - 0.6) * std::exp (-(t - 0.02) / 0.01);
    });
}

TEST_CASE ("AutomatedParam: the web app's one-shot envelope (X.hit)", "[dsp][param]")
{
    // audio.js X.hit: setValue(0,at), linear(pk,t1), exp(pk*.001,t3), linear(0,t3+.006)
    const double at = 0.0005, pk = 0.7, t1 = at + 0.0015, t3 = t1 + 0.12;
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (0.0f, at);
    p.linearRampToValueAtTime (static_cast<float> (pk), t1);
    p.exponentialRampToValueAtTime (static_cast<float> (pk * .001), t3);
    p.linearRampToValueAtTime (0.0f, t3 + .006);
    const double pkf = static_cast<float> (pk), endf = static_cast<float> (pk * .001);
    checkAgainst (render (p, 8000), [=] (double t)
    {
        if (t < at) return 0.0;
        if (t < t1) return pkf * (t - at) / (t1 - at);
        if (t < t3) return pkf * std::pow (endf / pkf, (t - t1) / (t3 - t1));
        if (t < t3 + .006) return endf + (0.0 - endf) * (t - t3) / .006;
        return 0.0;
    });
}

TEST_CASE ("AutomatedParam: a ramp with no earlier event starts when it was scheduled", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.4f);
    p.prepare (sr);
    render (p, 480); // now = 0.01 s
    p.linearRampToValueAtTime (1.0f, 0.02);
    std::vector<float> out (960);
    p.process (out.data(), 960);
    for (int i = 0; i < 960; ++i)
    {
        const double t = 0.01 + i / sr;
        REQUIRE (out[static_cast<size_t> (i)] == Catch::Approx (t < 0.02 ? 0.4 + 0.6 * (t - 0.01) / 0.01 : 1.0).margin (1e-5));
    }
}

TEST_CASE ("AutomatedParam: the release pattern (cancel, hold the value, ramp to 0)", "[dsp][param]")
{
    // audio.js smpRelease: cancelScheduledValues(now); setValueAtTime(g.value, now); linearRamp(0, now + rel)
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (0.0f, 0.0);
    p.linearRampToValueAtTime (1.0f, 0.1); // long attack, cut short
    render (p, 2400);                      // now = 0.05 s, value about 0.5
    const float held = p.getValue();
    CHECK (held == Catch::Approx (0.5).margin (0.001));
    p.cancelScheduledValues (0.05); // removes the ramp ending at 0.1 s
    p.setValueAtTime (held, 0.05);
    p.linearRampToValueAtTime (0.0f, 0.06);
    std::vector<float> out (960);
    p.process (out.data(), 960);
    for (int i = 0; i < 960; ++i)
    {
        const double t = 0.05 + i / sr;
        REQUIRE (out[static_cast<size_t> (i)] == Catch::Approx (t < 0.06 ? held * (1.0 - (t - 0.05) / 0.01) : 0.0).margin (1e-5));
    }
}

TEST_CASE ("AutomatedParam: a ramp after setTarget replaces it", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    p.setValueAtTime (0.3f, 0.0);
    p.setTargetAtTime (1.0f, 0.01, 0.005);
    p.linearRampToValueAtTime (0.9f, 0.02);
    checkAgainst (render (p, 1500), [] (double t)
    {
        if (t < 0.01) return 0.3;
        if (t < 0.02) return 0.3 + (0.9 - 0.3) * (t - 0.01) / 0.01;
        return 0.9;
    });
}

TEST_CASE ("AutomatedParam: value curves interpolate linearly", "[dsp][param]")
{
    static const float curve[] = { 0.0f, 1.0f, 0.5f };
    bb::dsp::AutomatedParam p (0.2f);
    p.prepare (sr);
    p.setValueCurveAtTime (curve, 3, 0.01, 0.02);
    checkAgainst (render (p, 2000), [] (double t)
    {
        if (t < 0.01) return 0.2;
        const double r = t - 0.01;
        if (r < 0.01) return r / 0.01;
        if (r < 0.02) return 1.0 - 0.5 * (r - 0.01) / 0.01;
        return 0.5;
    });
}

TEST_CASE ("AutomatedParam: modulation is added, then the sum is clamped", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (100.0f, 0.0f, 150.0f);
    p.prepare (sr);
    std::vector<float> mod { -200.0f, -50.0f, 0.0f, 25.0f, 80.0f }, out (5);
    CHECK_FALSE (p.process (out.data(), 5, mod.data()));
    CHECK (out == std::vector<float> { 0.0f, 50.0f, 100.0f, 125.0f, 150.0f });
    CHECK (p.process (out.data(), 5));
}

TEST_CASE ("AutomatedParam: times in the past are clamped to now", "[dsp][param]")
{
    bb::dsp::AutomatedParam p (0.0f);
    p.prepare (sr);
    render (p, 480);
    p.setValueAtTime (1.0f, 0.0); // in the past: takes effect now
    std::vector<float> out (4);
    p.process (out.data(), 4);
    CHECK (out[0] == 1.0f);
}

TEST_CASE ("AutomatedParam: long timelines stay exact as old events are dropped", "[dsp][param]")
{
    bb::dsp::AutomatedParam played (0.0f), reference (0.0f);
    played.prepare (sr);
    reference.prepare (sr);
    // 60 notes of the X.hit envelope, schedulable all at once in both
    for (auto* p : { &played, &reference })
        for (int k = 0; k < 15; ++k)
        {
            const double at = k * 0.02;
            p->setValueAtTime (0.0f, at);
            p->linearRampToValueAtTime (0.8f, at + 0.002);
            p->exponentialRampToValueAtTime (0.01f, at + 0.015);
            p->setTargetAtTime (0.0f, at + 0.015, 0.002);
        }
    // `played` drops events block by block; `reference` keeps them all
    const auto got = render (played, static_cast<int> (0.32 * sr), 128);
    for (size_t i = 0; i < got.size(); i += 7)
    {
        INFO ("sample " << i);
        REQUIRE (got[i] == Catch::Approx (reference.valueAt (static_cast<double> (i) / sr)).margin (1e-5));
    }
}

TEST_CASE ("AutomatedParam: a full event list refuses more", "[dsp][param]")
{
    bb::dsp::AutomatedParam p;
    p.prepare (sr);
    for (int k = 0; k < bb::dsp::AutomatedParam::maxEvents; ++k)
        REQUIRE (p.setValueAtTime (static_cast<float> (k), k * 0.001));
    CHECK_FALSE (p.setValueAtTime (1.0f, 1.0));
}
