#include "dsp/PitchTrack.h"
#include "engine/DemoVocal.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <cmath>

namespace js = bb::js;

TEST_CASE ("Demo vocal: an out-of-tune line in the song's key", "[vocals]")
{
    auto S = bb::model::demo();
    js::set (S, "bpm", 120.0);
    js::set (S, "key", 9);
    js::set (S, "scale", "minor");
    const double sr = 44100;
    const auto y = bb::engine::demoVocal (S, sr);
    CHECK (y.size() == static_cast<size_t> (std::ceil ((10 * .5 + .5) * sr)));
    float peak = 0;
    for (auto v : y)
        peak = std::max (peak, std::abs (v));
    CHECK (peak == Catch::Approx (.7f).margin (.001));
    // each note: the scale note, a little off (vocals.js: (sin (i * 2.7) * 32 + 12) cents)
    const auto pt = bb::dsp::analyzePitch (y, sr);
    const int expect[] = { 64, 62, 60, 57, 60, 62, 64, 69, 64, 60 }; // A minor degrees 4 3 2 0 2 3 4 7 4 2 from A3
    for (int i = 0; i < 10; ++i)
    {
        const double t0 = .2 + i * .5 + .2, t1 = .2 + i * .5 + .38; // after the slide in, before the fade
        std::vector<double> m;
        for (size_t k = 0; k < pt.f0.size(); ++k)
        {
            const double t = k * pt.hop;
            if (t >= t0 && t < t1 && pt.f0[k] > 0)
                m.push_back (bb::dsp::hzToMidi (pt.f0[k]));
        }
        REQUIRE_FALSE (m.empty());
        std::nth_element (m.begin(), m.begin() + static_cast<std::ptrdiff_t> (m.size() / 2), m.end());
        const double off = (std::sin (i * 2.7) * 32 + 12) / 100;
        INFO ("note " << i << ": heard " << m[m.size() / 2] << ", sung " << expect[i] + off);
        CHECK (m[m.size() / 2] == Catch::Approx (expect[i] + off).margin (.3));
    }
}
