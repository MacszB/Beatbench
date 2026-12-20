#include "dsp/BufferSource.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace
{
constexpr double sr = 48000.0;

std::shared_ptr<const bb::dsp::AudioData> ramp (int n, double rate = sr)
{
    auto d = std::make_shared<bb::dsp::AudioData>();
    d->sampleRate = rate;
    d->channels.assign (1, std::vector<float> (static_cast<size_t> (n)));
    for (int i = 0; i < n; ++i)
        d->channels[0][static_cast<size_t> (i)] = static_cast<float> (i);
    return d;
}

std::vector<float> play (bb::dsp::BufferSource& s, int n)
{
    std::vector<float> y (static_cast<size_t> (n));
    float* out[] = { y.data() };
    s.process (out, 1, n);
    return y;
}
} // namespace

TEST_CASE ("BufferSource: start time, offset and the end of the buffer", "[dsp][bufsrc]")
{
    bb::dsp::BufferSource s;
    s.prepare (sr);
    s.setBuffer (ramp (100));
    s.start (10 / sr, 20 / sr);
    const auto y = play (s, 200);
    CHECK (y[9] == 0.0f);
    CHECK (y[10] == 20.0f);
    CHECK (y[89] == 99.0f);
    CHECK (y[90] == 0.0f);
    CHECK (s.finished());
}

TEST_CASE ("BufferSource: playback rate, detune and buffer sample rate", "[dsp][bufsrc]")
{
    bb::dsp::BufferSource s;
    s.prepare (sr);
    s.setBuffer (ramp (1000));
    s.playbackRate.setValue (0.5f);
    s.start (0);
    auto y = play (s, 8);
    CHECK (y[3] == Catch::Approx (1.5)); // linear interpolation between samples

    bb::dsp::BufferSource up;
    up.prepare (sr);
    up.setBuffer (ramp (1000, 96000)); // a 96 kHz buffer plays two frames per output sample
    up.detune.setValue (1200);         // and an octave up
    up.start (0);
    y = play (up, 8);
    CHECK (y[3] == Catch::Approx (12.0));
}

TEST_CASE ("BufferSource: loops between loopStart and loopEnd, stops on time", "[dsp][bufsrc]")
{
    bb::dsp::BufferSource s;
    s.prepare (sr);
    s.setBuffer (ramp (100));
    s.loop = true;
    s.loopStart = 10 / sr;
    s.loopEnd = 20 / sr;
    s.start (0);
    s.stop (50 / sr);
    const auto y = play (s, 60);
    CHECK (y[19] == 19.0f);
    CHECK (y[20] == 10.0f);
    CHECK (y[30] == 10.0f);
    CHECK (y[49] == 19.0f);
    CHECK (y[50] == 0.0f);
}

TEST_CASE ("BufferSource: Chromium's whole-frame offset and sub-sample start", "[dsp][bufsrc]")
{
    // Measured in Chromium (ramp buffer, value = index): see the porting log
    struct Case { double startFrame, offsetFrames, rate; int firstFrame; float value; };
    for (const auto& c : { Case { 100.3, 0, 1, 101, .7f }, Case { 100.7, 0, 1, 101, .3f }, Case { 100.3, 10.4, 1, 101, 10.7f },
                           Case { 100, 10.4, 1, 100, 10.0f }, Case { 100.5, 0, 2, 101, 1.0f } })
    {
        bb::dsp::BufferSource s;
        s.prepare (sr);
        s.setBuffer (ramp (400));
        s.playbackRate.setValue (static_cast<float> (c.rate));
        s.start (c.startFrame / sr, c.offsetFrames / sr);
        const auto y = play (s, 256);
        INFO ("start " << c.startFrame << " offset " << c.offsetFrames);
        CHECK (y[static_cast<size_t> (c.firstFrame - 1)] == 0.0f);
        CHECK (y[static_cast<size_t> (c.firstFrame)] == Catch::Approx (c.value).margin (1e-4));
    }
}
