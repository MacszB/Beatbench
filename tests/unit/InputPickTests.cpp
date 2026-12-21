#include "engine/AudioEngine.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

namespace
{
// a voice-like signal: a few harmonics of a slowly gliding note, with some breath noise
std::vector<float> voice (int n, int delay, unsigned seed)
{
    std::vector<float> x (static_cast<size_t> (n), 0.0f);
    juce::Random r (static_cast<juce::int64> (seed));
    double ph = 0;
    for (int i = 0; i < n; ++i)
    {
        const int j = i - delay;
        const double f0 = 180 + 40 * std::sin (2 * juce::MathConstants<double>::pi * .7 * j / 48000.0);
        ph += 2 * juce::MathConstants<double>::pi * f0 / 48000;
        double v = 0;
        for (int h = 1; h <= 12; ++h)
            v += std::sin (h * ph) / h;
        x[static_cast<size_t> (i)] = static_cast<float> (.2 * v + .02 * (r.nextFloat() - .5));
    }
    // the second mic hears it later: shift
    if (delay > 0)
    {
        std::vector<float> y (x.size(), 0.0f);
        for (size_t i = static_cast<size_t> (delay); i < x.size(); ++i)
            y[i] = x[i - static_cast<size_t> (delay)];
        return y;
    }
    return x;
}
} // namespace

TEST_CASE ("Recording: a laptop's two-mic array isn't mixed into a hollow sound", "[recorder]")
{
    const int n = 48000;
    int chosen = -1;
    // a mic array: the same voice reaching the second mic 8 samples (a few cm) later
    const auto a = voice (n, 0, 1), b = voice (n, 8, 2);
    const auto out = pickInput (a, b, chosen);
    CHECK (chosen != 0);
    CHECK (out.size() == a.size());
    // a doubled mono feed (the same signal on both inputs) is mixed
    pickInput (a, a, chosen);
    CHECK (chosen == 0);
    // one mic plugged in, the other input silent: that one
    std::vector<float> quiet (static_cast<size_t> (n), 0.0f);
    pickInput (quiet, a, chosen);
    CHECK (chosen == 2);
    pickInput (a, quiet, chosen);
    CHECK (chosen == 1);
    // one input only
    pickInput (a, {}, chosen);
    CHECK (chosen == 1);
}
