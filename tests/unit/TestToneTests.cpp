#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "engine/AudioEngine.h"
#include "engine/TestTone.h"

#include <cmath>
#include <vector>

namespace
{
// Counts upward zero crossings to estimate the frequency of a mono signal.
double estimateFrequency (const std::vector<float>& x, double sampleRate)
{
    int first = -1, last = -1, crossings = 0;
    for (size_t i = 1; i < x.size(); ++i)
    {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            if (first < 0)
                first = static_cast<int> (i);
            last = static_cast<int> (i);
            ++crossings;
        }
    }
    if (crossings < 2)
        return 0.0;
    return (crossings - 1) * sampleRate / static_cast<double> (last - first);
}
} // namespace

TEST_CASE ("TestTone plays 440 Hz at -12 dBFS at any sample rate", "[engine][tone]")
{
    const double rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);

    bb::TestTone tone;
    tone.prepare (rate);

    std::vector<float> mono (static_cast<size_t> (rate)); // 1 second
    float* chans[1] = { mono.data() };
    tone.addTo (chans, 1, static_cast<int> (mono.size()));

    CHECK (estimateFrequency (mono, rate) == Catch::Approx (440.0).margin (0.5));

    float peak = 0.0f;
    for (auto s : mono)
        peak = std::max (peak, std::abs (s));
    CHECK (peak == Catch::Approx (bb::TestTone::defaultLevel).epsilon (0.001));
}

TEST_CASE ("AudioEngine is silent until the tone is enabled, and fills every channel", "[engine]")
{
    bb::AudioEngine engine;
    engine.prepare (48000.0);

    std::vector<float> left (512, 1.0f), right (512, 1.0f);
    float* chans[2] = { left.data(), right.data() };

    engine.renderBlock (chans, 2, 512);
    for (size_t i = 0; i < 512; ++i)
    {
        REQUIRE (left[i] == 0.0f);
        REQUIRE (right[i] == 0.0f);
    }
    CHECK (engine.getOutputPeak() == 0.0f);

    engine.setTestToneEnabled (true);
    engine.renderBlock (chans, 2, 512);
    CHECK (left[0] == 0.0f); // starts at phase 0: no click
    for (size_t i = 0; i < 512; ++i)
        REQUIRE (left[i] == right[i]);
    CHECK (engine.getOutputPeak() > 0.2f);
}

TEST_CASE ("AudioEngine plays a one-shot clip from its start, then silence", "[engine][clip]")
{
    bb::AudioEngine engine;
    engine.prepare (48000);
    auto clip = std::make_shared<bb::AudioEngine::Clip>();
    clip->left = { 0.1f, 0.2f, 0.3f };
    clip->right = { -0.1f, -0.2f, -0.3f };
    engine.playClip (clip);
    CHECK (engine.isClipPlaying());
    float l[4], r[4];
    float* out[] = { l, r };
    engine.renderBlock (out, 2, 4);
    CHECK (l[0] == 0.1f);
    CHECK (r[2] == -0.3f);
    CHECK (l[3] == 0.0f);
    CHECK_FALSE (engine.isClipPlaying());
    engine.renderBlock (out, 2, 4);
    CHECK (l[0] == 0.0f);
}

TEST_CASE ("A clip that loops, and one that takes over where it is", "[engine][clip]")
{
    bb::AudioEngine engine;
    engine.prepare (48000);
    const auto loop = [] (float from, size_t loopFrom, bool keeps)
    {
        auto c = std::make_shared<bb::AudioEngine::Clip>();
        for (int i = 0; i < 1000; ++i)
            c->left.push_back (from + static_cast<float> (i));
        c->right = c->left;
        c->loops = true;
        c->loopFrom = loopFrom;
        c->keepsPlace = keeps;
        return c;
    };
    std::vector<float> l (600), r (600);
    float* out[] = { l.data(), r.data() };
    engine.playClip (loop (1, 0, false));
    engine.renderBlock (out, 2, 600);
    CHECK (l[599] == 600);
    engine.renderBlock (out, 2, 600);
    CHECK (l[399] == 1000);
    CHECK (l[400] == 1); // from the start again, without a gap
    CHECK (engine.isClipPlaying());
    CHECK (engine.clipPlayed() == 200);
    // a changed one carries on at the same place
    engine.playClip (loop (5001, 0, true));
    for (int i = 0; i < 3; ++i)
        engine.renderBlock (out, 2, 600);
    CHECK (l[599] == 5001 + 999); // 200 + 3 * 600
    // an intro, then only the part after it over and over, from the middle
    auto c = loop (1, 750, false);
    c->startAt = 500;
    engine.playClip (c);
    engine.renderBlock (out, 2, 600);
    engine.renderBlock (out, 2, 600);
    CHECK (engine.clipPlayed() >= 750);
    CHECK (engine.isClipPlaying());
    engine.fadeClip();
    for (int i = 0; i < 6; ++i)
        engine.renderBlock (out, 2, 600);
    CHECK_FALSE (engine.isClipPlaying());
    CHECK (l[599] == 0);
}

TEST_CASE ("Previews started one after another: none is freed while the audio thread may read it", "[engine][clip]")
{
    bb::AudioEngine engine;
    engine.prepare (48000);
    const auto clip = [] { auto c = std::make_shared<bb::AudioEngine::Clip>(); c->left.assign (48000, .1f); c->right = c->left; return c; };
    std::vector<float> l (480), r (480);
    float* out[] = { l.data(), r.data() };
    std::weak_ptr<const bb::AudioEngine::Clip> first;
    {
        auto c = clip();
        first = c;
        engine.playClip (c);
    }
    engine.renderBlock (out, 2, 480); // the audio thread is on the first one now
    for (int i = 0; i < 20; ++i)      // arrow keys held down, all within one block
        engine.playClip (clip());
    CHECK_FALSE (first.expired());
    for (int i = 0; i < 4; ++i)
        engine.renderBlock (out, 2, 480);
    engine.playClip (clip());
    CHECK (first.expired()); // moved on, faded out: let go
}
