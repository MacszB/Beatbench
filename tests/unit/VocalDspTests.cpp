#include "dsp/VocalDsp.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb::dsp;

TEST_CASE ("clean-up takes out hum and hiss and keeps the voice", "[vdsp]")
{
    const double sr = 44100;
    juce::Random rnd (3);
    // a 'voice' (220 Hz with harmonics) from 1 s to 3 s, over hiss and 50 Hz hum all through; a count-in of room sound
    std::vector<float> x (static_cast<size_t> (sr * 4)), pre (static_cast<size_t> (sr * 1));
    const auto room = [&] (size_t i) { return .01f * (rnd.nextFloat() * 2 - 1) + .02f * static_cast<float> (std::sin (2 * 3.14159265 * 50 * i / sr) + .5 * std::sin (2 * 3.14159265 * 100 * i / sr)); };
    for (size_t i = 0; i < pre.size(); ++i)
        pre[i] = room (i);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = i / sr;
        const double v = t > 1 && t < 3 ? .3 * std::sin (2 * 3.14159265 * 220 * t) + .1 * std::sin (2 * 3.14159265 * 440 * t) : 0;
        x[i] = room (i) + static_cast<float> (v);
    }
    vdsp::CleanInfo info;
    const auto y = vdsp::clean (x, sr, &pre, {}, info);
    const auto rms = [sr] (const std::vector<float>& s, double a, double b)
    {
        double e = 0;
        for (auto i = static_cast<size_t> (a * sr); i < static_cast<size_t> (b * sr); ++i)
            e += s[i] * s[i];
        return std::sqrt (e / ((b - a) * sr));
    };
    INFO ("hum " << info.hum << ", from " << info.src << ", noise " << info.db << " dB; gap " << rms (x, .2, .8) << " -> " << rms (y, .2, .8) << ", voice " << rms (x, 1.5, 2.5) << " -> " << rms (y, 1.5, 2.5));
    CHECK (info.hum == 50);
    CHECK (info.src == "count-in");
    CHECK (rms (y, .2, .8) < rms (x, .2, .8) * .25);   // the room is mostly gone
    CHECK (rms (y, 1.5, 2.5) > rms (x, 1.5, 2.5) * .85); // the voice stays
}

TEST_CASE ("the FFT goes there and back", "[vdsp]")
{
    std::vector<double> re (64), im (64, 0.0);
    for (size_t i = 0; i < re.size(); ++i)
        re[i] = std::sin (i * .3) + .2 * std::cos (i * 1.1);
    const auto keep = re;
    vdsp::fft (re, im, false);
    vdsp::fft (re, im, true);
    double worst = 0;
    for (size_t i = 0; i < re.size(); ++i)
        worst = std::max (worst, std::abs (re[i] - keep[i]));
    CHECK (worst < 1e-12);
}

#include "dsp/PitchTrack.h"

TEST_CASE ("auto-tune pulls a flat note onto the scale and PSOLA moves the pitch", "[vdsp]")
{
    const double sr = 44100;
    // A3 sung 40 cents flat for 1 s
    const double f = 220 * std::pow (2.0, -40 / 1200.0);
    std::vector<float> x (44100);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double ph = 2 * 3.14159265358979 * f * static_cast<double> (i) / sr;
        x[i] = static_cast<float> (.4 * std::sin (ph) + .15 * std::sin (2 * ph) + .08 * std::sin (3 * ph));
    }
    const auto an = analyzePitch (x, sr);
    std::array<bool, 12> chromatic;
    chromatic.fill (true);
    vdsp::Tune tune;
    tune.speed = 0; // straight onto the note
    const auto curve = vdsp::shiftCurve (an.f0, an.hop, tune, chromatic, {}, {});
    // in the middle of the note the shift is about +40 cents, and the note is A3
    const auto mid = curve.shift.size() / 2;
    CHECK (std::abs (curve.shift[mid] - .4) < .08);
    CHECK (std::lround (curve.note[mid]) == 57);
    CHECK (vdsp::segments (curve).size() >= 1);
    // PSOLA by that curve: the result is in tune
    const auto y = vdsp::psola (x, sr, an.f0, an.hop, curve.shift);
    const auto an2 = analyzePitch (y, sr);
    std::vector<double> m;
    for (auto v : an2.f0)
        if (v > 0)
            m.push_back (hzToMidi (v));
    REQUIRE (m.size() > 20);
    std::sort (m.begin(), m.end());
    CHECK (std::abs (m[m.size() / 2] - 57) < .1);
}
