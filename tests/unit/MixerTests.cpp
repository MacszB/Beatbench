#include "engine/Mixer.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
using bb::engine::StereoBlock;
using bb::engine::Strip;
constexpr double sr = 48000.0;
constexpr int Q = bb::engine::quantum;

// Runs a strip for `quanta` blocks of silence so its setTarget values settle.
void settle (Strip& s, int quanta = 1500)
{
    StereoBlock m, r, d;
    for (int i = 0; i < quanta; ++i)
        s.process (Q, m, r, d);
}

struct Buses
{
    std::vector<float> ml, mr, rl, dl;
};

// An impulse (L = R = 1) into the strip, then `n` samples of the buses.
Buses impulse (Strip& s, int n)
{
    Buses b;
    s.input.l[0] = s.input.r[0] = 1.0f;
    for (int done = 0; done < n; done += Q)
    {
        StereoBlock m, r, d;
        s.process (Q, m, r, d);
        b.ml.insert (b.ml.end(), m.l, m.l + Q);
        b.mr.insert (b.mr.end(), m.r, m.r + Q);
        b.rl.insert (b.rl.end(), r.l, r.l + Q);
        b.dl.insert (b.dl.end(), d.l, d.l + Q);
    }
    return b;
}

void setAll (Strip& s, float vol, float pan, float rev, float dly, float wid)
{
    s.out.setValue (vol * vol);
    s.pan.pan.setValue (pan);
    s.rs.setValue (rev);
    s.ds.setValue (dly * .8f);
    s.hz.delayTime.setValue (wid * .014f);
}
} // namespace

TEST_CASE ("Strip: flat settings pass the signal at vol squared, sends after the fader", "[engine][mixer]")
{
    Strip s (sr, 0);
    setAll (s, 0.8f, 0, 0.25f, 0.5f, 0);
    settle (s, 2);
    const auto b = impulse (s, Q);
    CHECK (b.ml[0] == Catch::Approx (0.64).epsilon (1e-4)); // 0 dB shelves and peak are flat
    CHECK (b.mr[0] == Catch::Approx (0.64).epsilon (1e-4));
    CHECK (b.ml[1] == Catch::Approx (0.0).margin (1e-4));
    CHECK (b.rl[0] == Catch::Approx (0.64 * 0.25).epsilon (1e-4));
    CHECK (b.dl[0] == Catch::Approx (0.64 * 0.4).epsilon (1e-4));
}

TEST_CASE ("Strip: width delays the right side by up to 14 ms", "[engine][mixer]")
{
    Strip s (sr, 0);
    setAll (s, 1, 0, 0, 0, 1);
    settle (s, 2);
    const auto b = impulse (s, 1024);
    const int d = static_cast<int> (std::lround (0.014f * sr)); // 672
    CHECK (b.ml[0] == Catch::Approx (1.0).epsilon (1e-4));
    CHECK (b.mr[static_cast<size_t> (d)] == Catch::Approx (1.0).epsilon (1e-3));
    CHECK (b.mr[0] == Catch::Approx (0.0).margin (1e-4));
}

TEST_CASE ("Strip: hard left pan folds the right side in", "[engine][mixer]")
{
    Strip s (sr, 0);
    setAll (s, 1, -1, 0, 0, 0);
    settle (s, 2);
    const auto b = impulse (s, Q);
    CHECK (b.ml[0] == Catch::Approx (2.0).epsilon (1e-4));
    CHECK (b.mr[0] == Catch::Approx (0.0).margin (1e-4));
}

TEST_CASE ("Strip: drive shapes through the 2x curve, delayed 128 frames, with compensation", "[engine][mixer]")
{
    Strip s (sr, 0);
    setAll (s, 1, 0, 0, 0, 0);
    s.setDrive (0.5);
    CHECK (s.base() == Catch::Approx (1 / 1.55));
    s.dk.setValue (static_cast<float> (s.base()));
    settle (s, 2);
    // a slow, quiet ramp: tanh(k x)/tanh(k) with k = 13 is about 13 x
    s.input.l[0] = s.input.r[0] = 0.0f;
    std::vector<float> outL;
    for (int q = 0; q < 8; ++q)
    {
        for (int i = 0; i < Q; ++i)
            s.input.l[i] = s.input.r[i] = 0.001f;
        StereoBlock m, r, d;
        s.process (Q, m, r, d);
        outL.insert (outL.end(), m.l, m.l + Q);
    }
    const double k = 1 + 0.5 * 24;
    const double expected = std::tanh (k * 0.001) / std::tanh (k) / 1.55;
    // symmetric linear-phase resamplers: the step is half-way up at the 128-frame latency
    CHECK (std::abs (outL[60]) < 0.05 * expected);
    size_t half = 0;
    while (half < outL.size() && outL[half] < expected / 2)
        ++half;
    INFO ("half-way at " << half << ", outL[120..136]: " << outL[120] << " " << outL[124] << " " << outL[127] << " " << outL[128] << " " << outL[132]);
    CHECK (half == 128);
    CHECK (outL[900] == Catch::Approx (expected).epsilon (0.01)); // settled DC through the curve
    s.setDrive (0.0);
    CHECK (s.base() == 1.0);
}

TEST_CASE ("Strip: the EQ uses the strip's three filters", "[engine][mixer]")
{
    Strip s (sr, 0);
    s.lo.gain.setValue (12);
    using C = bb::dsp::Biquad;
    const auto lo = C::coefficients (C::Type::lowshelf, sr, 180, .7, 12, 0);
    CHECK (C::magnitude (lo, sr, 20) == Catch::Approx (std::pow (10, 12 / 20.0)).epsilon (0.02));
    CHECK (s.mid.getType() == C::Type::peaking);
    CHECK (s.hi.getType() == C::Type::highshelf);
}

TEST_CASE ("Mixer: the demo song's settings, silence in, silence out", "[engine][mixer]")
{
    bb::engine::Mixer m;
    m.prepare (sr);
    const auto demo = bb::model::demo();
    m.sync (demo, 0, false);
    std::vector<float> l (48000), r (48000);
    float* out[] = { l.data(), r.data() };
    m.process (out, 48000);
    for (size_t i = 0; i < l.size(); ++i)
        REQUIRE (l[i] == 0.0f);
    CHECK (m.findStrip (bb::js::get (bb::js::get (demo, "channels")[0], "id").toString()) != nullptr);
}

TEST_CASE ("Mixer: master width 0 sums to mono; the delay echoes at 3/4 beat", "[engine][mixer]")
{
    bb::engine::Mixer m;
    m.prepare (sr);
    auto project = bb::model::blank();
    bb::js::set (project, "mwid", 0.0);
    bb::js::set (project, "bpm", 120.0);
    auto ch = bb::js::get (project, "channels")[0];
    bb::js::set (ch, "vol", 1.0);
    bb::js::set (ch, "rev", 0.0);
    bb::js::set (ch, "dly", 1.0);
    bb::js::set (ch, "pan", -1.0); // all of it on the left before the master
    m.sync (project, 0, false);

    const int settleSamples = 48000;
    std::vector<float> l (settleSamples), r (settleSamples);
    float* out[] = { l.data(), r.data() };
    m.process (out, settleSamples);

    auto& s = m.strip (bb::js::get (ch, "id").toString());
    const int n = 48000;
    std::vector<float> L (n), R (n);
    float* o[] = { L.data(), R.data() };
    s.input.l[0] = s.input.r[0] = 0.25f;
    m.process (o, n);

    // mono: both sides equal
    for (int i = 0; i < 2000; ++i)
        REQUIRE (L[static_cast<size_t> (i)] == Catch::Approx (R[static_cast<size_t> (i)]).margin (1e-6));
    // the dry hit arrives after the compressors' 6 ms look-ahead (2 x 288 frames)
    int dryPeak = 0;
    for (int i = 0; i < 4000; ++i)
        if (std::abs (L[static_cast<size_t> (i)]) > std::abs (L[static_cast<size_t> (dryPeak)]))
            dryPeak = i;
    CHECK (dryPeak == 576);
    // the first echo comes 60/120 * .75 = 0.375 s later
    int echoPeak = 4000;
    for (int i = 4000; i < n; ++i)
        if (std::abs (L[static_cast<size_t> (i)]) > std::abs (L[static_cast<size_t> (echoPeak)]))
            echoPeak = i;
    CHECK (std::abs (echoPeak - (576 + 18000)) <= 3);
}

TEST_CASE ("Mixer: a duck dips the strip's gain and lets it back (audio.js env)", "[engine][mixer]")
{
    bb::engine::Mixer m;
    m.prepare (sr);
    auto& s = m.strip ("x");
    m.duck ("x", 0.1, 0.7, 0.22);
    // dip: setTarget(base * .3, .1, .009/3 + .0004); back: setTarget(base, .1 + .034, .22/3)
    const double tau1 = .009 / 3 + .0004, tau2 = .22 / 3;
    const double atDip = 1 + (0.3 - 1) * (1 - std::exp (-(0.134 - 0.1) / tau1));
    CHECK (s.dk.valueAt (0.0999) == Catch::Approx (1.0));
    CHECK (s.dk.valueAt (0.134) == Catch::Approx (atDip).epsilon (1e-4));
    CHECK (s.dk.valueAt (0.134 + tau2) == Catch::Approx (1 + (atDip - 1) * std::exp (-1.0)).epsilon (1e-4));
}
