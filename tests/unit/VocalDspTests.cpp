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
