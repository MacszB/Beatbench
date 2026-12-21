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

TEST_CASE ("Recording: monitoring through the track's voice effects", "[recorder]")
{
    AudioEngine engine;
    engine.startRecording();
    engine.setMonitoring (true);
    const int n = 480;
    std::vector<float> in (static_cast<size_t> (n)), outL (static_cast<size_t> (n)), outR (static_cast<size_t> (n));
    double ph = 0;
    const auto block = [&]
    {
        for (auto& v : in)
        {
            v = static_cast<float> (.3 * std::sin (ph));
            ph += 2 * juce::MathConstants<double>::pi * 440 / 48000;
        }
        std::fill (outL.begin(), outL.end(), 0.0f);
        std::fill (outR.begin(), outR.end(), 0.0f);
        const float* ins[] = { in.data() };
        float* outs[] = { outL.data(), outR.data() };
        engine.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, n, {});
    };
    // dry: the microphone as it is, on both sides
    block();
    double diff = 0;
    for (int i = 0; i < n; ++i)
        diff = std::max (diff, (double) std::abs (outL[(size_t) i] - in[(size_t) i]));
    CHECK (diff < 1e-6);
    // through a radio voice at the track's volume .85, centred
    auto fx = juce::JSON::parse (R"({"radio": 0.9, "comp": 0.6})");
    engine.setMonitorFx (std::make_shared<AudioEngine::MonitorFx> (48000, fx, .85, 0.0));
    double eIn = 0, eOut = 0, d2 = 0;
    for (int b = 0; b < 20; ++b)
    {
        block();
        if (b < 10)
            continue; // let it settle
        for (int i = 0; i < n; ++i)
        {
            eIn += in[(size_t) i] * (double) in[(size_t) i];
            eOut += outL[(size_t) i] * (double) outL[(size_t) i];
            d2 += std::abs (outL[(size_t) i] - in[(size_t) i]);
        }
    }
    INFO ("in rms " << std::sqrt (eIn / (10 * n)) << ", out rms " << std::sqrt (eOut / (10 * n)));
    CHECK (eOut > 1e-6);           // it is heard
    CHECK (d2 / (10 * n) > .01);   // and it is not the bare microphone
    CHECK (std::abs (outL[100] - outR[100]) < .05); // centred
    // off again: dry
    engine.setMonitorFx (nullptr);
    block();
    diff = 0;
    for (int i = 0; i < n; ++i)
        diff = std::max (diff, (double) std::abs (outL[(size_t) i] - in[(size_t) i]));
    CHECK (diff < 1e-6);
    engine.stopRecording();
}

#include "model/JsValue.h"
#include "model/Project.h"

TEST_CASE ("Recording: a new vocal track's monitor level", "[recorder]")
{
    AudioEngine engine;
    engine.startRecording();
    engine.setMonitoring (true);
    const auto ch = model::mkVocal ("Vocals");
    engine.setMonitorFx (std::make_shared<AudioEngine::MonitorFx> (48000, js::get (js::get (ch, "vox"), "fx"), js::toNumber (js::get (ch, "vol")), 0.0));
    const int n = 480;
    std::vector<float> in ((size_t) n), l ((size_t) n), r ((size_t) n);
    double ph = 0, eIn = 0, eOut = 0;
    for (int b = 0; b < 40; ++b)
    {
        for (auto& v : in)
        {
            v = static_cast<float> (.3 * std::sin (ph) * (.6 + .4 * std::sin (ph / 97)));
            ph += 2 * juce::MathConstants<double>::pi * 220 / 48000;
        }
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        const float* ins[] = { in.data() };
        float* outs[] = { l.data(), r.data() };
        engine.audioDeviceIOCallbackWithContext (ins, 1, outs, 2, n, {});
        if (b >= 10)
            for (int i = 0; i < n; ++i)
            {
                eIn += in[(size_t) i] * (double) in[(size_t) i];
                eOut += l[(size_t) i] * (double) l[(size_t) i];
            }
    }
    const double dB = 10 * std::log10 (eOut / eIn);
    WARN ("a new vocal track's monitor: " << dB << " dB against the bare microphone");
    CHECK (dB > -12);
    CHECK (dB < 9);
    engine.stopRecording();
}
