#include "dsp/Biquad.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
using bb::dsp::Biquad;
using T = Biquad::Type;
constexpr double sr = 48000.0;
constexpr double pi = 3.14159265358979323846;

double db (double g) { return std::pow (10.0, g / 20.0); }
double mag (T t, double f0, double q, double g, double at) { return Biquad::magnitude (Biquad::coefficients (t, sr, f0, q, g, 0), sr, at); }

// Steady-state amplitude of a sine at `hz` after the filter.
double measure (Biquad& f, double hz)
{
    const int n = 48000;
    std::vector<float> buf (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        buf[static_cast<size_t> (i)] = static_cast<float> (std::sin (2 * pi * hz * i / sr));
    float* ch[] = { buf.data() };
    f.process (ch, ch, 1, n);
    double sum = 0; // RMS x sqrt 2 over whole cycles (a sample peak misses the true peak)
    for (int i = n / 2; i < n; ++i)
        sum += static_cast<double> (buf[static_cast<size_t> (i)]) * buf[static_cast<size_t> (i)];
    return std::sqrt (2 * sum / (n / 2));
}
} // namespace

TEST_CASE ("Biquad: the spec's filters have their textbook gains", "[dsp][biquad]")
{
    const double f0 = 1000;
    CHECK (mag (T::lowpass, f0, 0, 0, f0) == Catch::Approx (1.0).epsilon (1e-9));      // Q in dB: 0 dB peak
    CHECK (mag (T::lowpass, f0, 6, 0, f0) == Catch::Approx (db (6)).epsilon (1e-9));
    CHECK (mag (T::lowpass, f0, 0, 0, 10) == Catch::Approx (1.0).epsilon (1e-3));
    CHECK (mag (T::highpass, f0, 3, 0, f0) == Catch::Approx (db (3)).epsilon (1e-9));
    CHECK (mag (T::highpass, f0, 0, 0, 20000) == Catch::Approx (1.0).epsilon (1e-2));
    CHECK (mag (T::bandpass, f0, 0.7, 0, f0) == Catch::Approx (1.0).epsilon (1e-9));
    CHECK (mag (T::notch, f0, 0.7, 0, f0) == Catch::Approx (0.0).margin (1e-9));
    CHECK (mag (T::peaking, f0, 0.8, 9, f0) == Catch::Approx (db (9)).epsilon (1e-9));
    CHECK (mag (T::peaking, f0, 0.8, -12, f0) == Catch::Approx (db (-12)).epsilon (1e-9));
    CHECK (mag (T::lowshelf, 180, 0, 12, 1) == Catch::Approx (db (12)).epsilon (1e-3));
    CHECK (mag (T::lowshelf, 180, 0, 12, 23999) == Catch::Approx (1.0).epsilon (1e-3));
    CHECK (mag (T::highshelf, 5200, 0, -12, 23999) == Catch::Approx (db (-12)).epsilon (1e-3));
    CHECK (mag (T::highshelf, 5200, 0, -12, 1) == Catch::Approx (1.0).epsilon (1e-3));
    for (double at : { 50.0, 1000.0, 15000.0 })
        CHECK (mag (T::allpass, f0, 2, 0, at) == Catch::Approx (1.0).epsilon (1e-9));
}

TEST_CASE ("Biquad: Chromium's edge cases at 0 Hz, Nyquist and Q = 0", "[dsp][biquad]")
{
    const auto c = [] (T t, double f, double q, double g = 0) { return Biquad::coefficients (t, sr, f, q, g, 0); };
    CHECK (c (T::lowpass, 0, 1).b0 == 0.0);
    CHECK (c (T::lowpass, 30000, 1).b0 == 1.0); // above Nyquist: passes
    CHECK (c (T::highpass, 0, 1).b0 == 1.0);
    CHECK (c (T::bandpass, 1000, 0).b0 == 1.0);
    CHECK (c (T::notch, 1000, 0).b0 == 0.0);
    CHECK (c (T::allpass, 1000, 0).b0 == -1.0);
    CHECK (c (T::peaking, 1000, 0, 6).b0 == Catch::Approx (db (6)));
    CHECK (c (T::lowshelf, 24000, 0, 6).b0 == Catch::Approx (db (6)));
    // detune shifts the frequency: 1200 cents = one octave
    CHECK (Biquad::coefficients (T::lowpass, sr, 500, 1, 0, 1200).b0 == Catch::Approx (c (T::lowpass, 1000, 1).b0));
}

TEST_CASE ("Biquad: processing matches the coefficients' response", "[dsp][biquad]")
{
    Biquad f;
    f.prepare (sr);
    f.setType (T::lowpass);
    f.frequency.setValue (2000);
    f.Q.setValue (6);
    CHECK (measure (f, 2000) == Catch::Approx (db (6)).epsilon (0.01));
    f.reset();
    CHECK (measure (f, 8000) == Catch::Approx (mag (T::lowpass, 2000, 6, 0, 8000)).epsilon (0.02));
}

TEST_CASE ("Biquad: a moving frequency recomputes coefficients every sample", "[dsp][biquad]")
{
    const int n = 1000;
    Biquad f;
    f.prepare (sr);
    f.setType (T::bandpass);
    f.Q.setValue (4);
    f.frequency.setValueAtTime (300, 0);
    f.frequency.exponentialRampToValueAtTime (6000, static_cast<double> (n) / sr);

    std::vector<float> x (n), y (n);
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = (i % 37) / 18.0f - 1.0f;
    const float* in[] = { x.data() };
    float* out[] = { y.data() };
    f.process (in, out, 1, n);

    // Reference: the same filter with coefficients from the spec's ramp at each sample time
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const auto freq = static_cast<float> (300 * std::pow (6000.0 / 300, t / (n / sr)));
        const auto c = Biquad::coefficients (T::bandpass, sr, freq, 4, 0, 0);
        const double xi = x[static_cast<size_t> (i)];
        const double yi = c.b0 * xi + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
        x2 = x1; x1 = xi; y2 = y1; y1 = yi;
        REQUIRE (y[static_cast<size_t> (i)] == Catch::Approx (yi).margin (2e-4));
    }
}
