#include "dsp/Oscillator.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

namespace
{
using bb::dsp::Oscillator;
using bb::dsp::PeriodicWave;
constexpr double sr = 48000.0;
constexpr double pi = 3.14159265358979323846;

std::vector<float> run (Oscillator& o, int n)
{
    std::vector<float> y (static_cast<size_t> (n));
    o.process (y.data(), n);
    return y;
}

// Amplitude of the component at `hz` (DFT over whole cycles).
double componentAt (const std::vector<float>& y, double hz)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < y.size(); ++i)
    {
        re += y[i] * std::cos (2 * pi * hz * static_cast<double> (i) / sr);
        im += y[i] * std::sin (2 * pi * hz * static_cast<double> (i) / sr);
    }
    return 2 * std::sqrt (re * re + im * im) / static_cast<double> (y.size());
}
} // namespace

TEST_CASE ("PeriodicWave: Chromium's table layout", "[dsp][osc]")
{
    CHECK (PeriodicWave::tableSizeFor (44100) == 4096);
    CHECK (PeriodicWave::tableSizeFor (48000) == 4096);
    CHECK (PeriodicWave::tableSizeFor (96000) == 16384);
    const auto w = PeriodicWave::basic (PeriodicWave::Basic::sawtooth, sr);
    CHECK (w->numRanges() == 36);
    CHECK (w->partialsInRange (0) == 2048);
    CHECK (w->partialsInRange (3) == 1024); // one octave fewer
}

TEST_CASE ("Oscillator: a sine starts at zero phase and stays in tune", "[dsp][osc]")
{
    Oscillator o;
    o.prepare (sr);
    o.setWave (PeriodicWave::basic (PeriodicWave::Basic::sine, sr));
    o.frequency.setValue (1000);
    o.start (0);
    const auto y = run (o, 4800);
    for (size_t i = 0; i < y.size(); ++i)
        REQUIRE (y[i] == Catch::Approx (std::sin (2 * pi * 1000 * static_cast<double> (i) / sr)).margin (2e-4));
}

TEST_CASE ("Oscillator: built-in waves are band-limited and normalised", "[dsp][osc]")
{
    for (auto type : { PeriodicWave::Basic::square, PeriodicWave::Basic::sawtooth, PeriodicWave::Basic::triangle })
    {
        Oscillator o;
        o.prepare (sr);
        o.setWave (PeriodicWave::basic (type, sr));
        o.frequency.setValue (100);
        o.start (0);
        const auto low = run (o, 48000);
        float peak = 0;
        double dc = 0;
        for (auto v : low)
        {
            peak = std::max (peak, std::abs (v));
            dc += v;
        }
        CHECK (peak <= 1.0001f);
        CHECK (peak > 0.9f); // normalised on the fullest table; sparser tables overshoot less
        CHECK (std::abs (dc / 48000) < 1e-3);
    }

    // An 11 kHz square: its 3rd harmonic (33 kHz) is above Nyquist, so only the fundamental is left
    Oscillator o;
    o.prepare (sr);
    o.setWave (PeriodicWave::basic (PeriodicWave::Basic::square, sr));
    o.frequency.setValue (11000);
    o.start (0);
    const auto hi = run (o, 48000);
    double energy = 0;
    for (auto v : hi)
        energy += static_cast<double> (v) * v;
    const double fundamental = componentAt (hi, 11000);
    CHECK (fundamental * fundamental / 2 == Catch::Approx (energy / 48000).epsilon (0.01)); // all energy in it
    CHECK (componentAt (hi, 48000 - 33000) < 1e-3); // no alias of the 3rd harmonic
}

TEST_CASE ("Oscillator: start, stop and detune", "[dsp][osc]")
{
    Oscillator o;
    o.prepare (sr);
    o.setWave (PeriodicWave::basic (PeriodicWave::Basic::sine, sr));
    o.frequency.setValue (500);
    o.detune.setValue (1200); // an octave up: 1 kHz
    o.start (100 / sr);
    o.stop (4900 / sr);
    const auto y = run (o, 5000);
    CHECK (y[99] == 0.0f);
    CHECK (y[100] == 0.0f); // phase 0 at the start
    CHECK (y[112] == Catch::Approx (std::sin (2 * pi * 1000 * 12 / sr)).margin (2e-4));
    CHECK (y[4900] == 0.0f);
    CHECK (o.finished());
}

TEST_CASE ("PeriodicWave: custom coefficients, with and without normalisation", "[dsp][osc]")
{
    const float real[] = { 0, 0, 0 }, imag[] = { 0, 2, 0 };
    for (bool disable : { false, true })
    {
        Oscillator o;
        o.prepare (sr);
        o.setWave (PeriodicWave::create (real, imag, 3, sr, disable));
        o.frequency.setValue (1000);
        o.start (0);
        const auto y = run (o, 4800);
        CHECK (componentAt (y, 1000) == Catch::Approx (disable ? 2.0 : 1.0).epsilon (1e-3));
    }
}

TEST_CASE ("Oscillator: audio-rate frequency input (FM)", "[dsp][osc]")
{
    Oscillator o;
    o.prepare (sr);
    o.setWave (PeriodicWave::basic (PeriodicWave::Basic::sine, sr));
    o.frequency.setValue (1000);
    o.start (0);
    std::vector<float> mod (480, 500.0f), y (480);
    o.process (y.data(), 480, mod.data());
    CHECK (y[10] == Catch::Approx (std::sin (2 * pi * 1500 * 10 / sr)).margin (2e-4));
}

TEST_CASE ("Oscillator: an event at the start time applies from the first frame", "[dsp][osc]")
{
    // (Chromium applies it up to 64 frames late in the start quantum: a defect, not reproduced.)
    for (int startFrame : { 128 + 45, 384 + 57, 384 + 100, 256 })
    {
        Oscillator o;
        o.prepare (44100);
        o.setWave (PeriodicWave::basic (PeriodicWave::Basic::sine, 44100));
        o.frequency.setValue (100);
        const double start = startFrame / 44100.0;
        o.detune.setValueAtTime (1200, start); // 200 Hz from the start
        o.start (start);
        std::vector<float> y (2048);
        for (int i = 0; i < 2048; i += 128)
            o.process (y.data() + i, 128);
        INFO ("start frame " << startFrame);
        for (int k : { 1, 20, 90 })
            CHECK (y[static_cast<size_t> (startFrame + k)] == Catch::Approx (std::sin (2 * pi * k * 200.0 / 44100)).margin (2e-3));
    }
}

TEST_CASE ("Oscillator: a start between frames is sub-sample accurate", "[dsp][osc]")
{
    // The first frame carries the phase reached since the start time, with or without automation.
    for (const double startFrame : { 300.25, 1000.6, 127.5, 2000.1, 100.3, 50.5 })
        for (const bool automate : { false, true })
        {
            Oscillator o;
            o.prepare (44100);
            o.setWave (PeriodicWave::basic (PeriodicWave::Basic::sine, 44100));
            o.frequency.setValue (1000);
            if (automate)
                o.frequency.setValueAtTime (1000, 0);
            o.start (startFrame / 44100);
            std::vector<float> y (4096);
            for (int i = 0; i < 4096; i += 128)
                o.process (y.data() + i, 128);
            const double first = std::ceil (startFrame - 1e-9);
            INFO ("start " << startFrame << (automate ? " with automation" : ""));
            CHECK (y[static_cast<size_t> (first)] == Catch::Approx (std::sin (2 * pi * 1000 * (first - startFrame) / 44100)).margin (1e-3));
        }
}