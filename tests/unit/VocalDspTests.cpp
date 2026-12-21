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

TEST_CASE ("process: tuned, with a harmony a third up on both sides", "[vdsp]")
{
    const double sr = 44100;
    std::vector<float> x (44100);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double ph = 2 * 3.14159265358979 * 220 * static_cast<double> (i) / sr;
        x[i] = static_cast<float> (.3 * std::sin (ph) + .1 * std::sin (2 * ph));
    }
    const auto an = analyzePitch (x, sr);
    std::array<bool, 12> cmaj {}; // C major
    for (int pc : { 0, 2, 4, 5, 7, 9, 11 })
        cmaj[static_cast<size_t> (pc)] = true;
    CHECK (vdsp::harmInterval (57, "+3", cmaj) == 3); // A to C: a minor third in C major
    CHECK (vdsp::harmInterval (60, "+3", cmaj) == 4); // C to E
    vdsp::Harm h;
    h.a = "+3";
    const auto r = vdsp::process (x, sr, an.f0, an.rms, an.hop, {}, {}, h, false, 0, cmaj, {});
    REQUIRE (r.y2.size() == x.size());
    double dl = 0, dr = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        dl += std::abs (r.y[i]);
        dr += std::abs (r.y2[i]);
    }
    CHECK (dl > 1000);
    CHECK (dr > 1000);
    CHECK (vdsp::neutral ({ false }, {}, {}, false, 0, false));
    CHECK (! vdsp::neutral ({ false }, {}, h, false, 0, false));
    // the vocoder and whisper make sound of the same length
    CHECK (vdsp::vocoder (x, sr, an.f0, an.hop, std::vector<float> (an.f0.size(), 0.0f)).size() == x.size());
    CHECK (vdsp::whisper (x).size() == x.size());
}

TEST_CASE ("the key of a melody", "[vdsp]")
{
    // a G major scale up and down, 10 frames a note
    std::vector<float> f0, conf;
    for (int m : { 67, 69, 71, 72, 74, 76, 78, 79, 78, 76, 74, 72, 71, 69, 67, 71, 74, 67 })
        for (int k = 0; k < 10; ++k)
        {
            f0.push_back (static_cast<float> (440 * std::pow (2.0, (m - 69) / 12.0)));
            conf.push_back (.9f);
        }
    const auto k = vdsp::detectKey ({ { f0, conf } }, std::nullopt);
    REQUIRE (k.has_value());
    CHECK (k->key == 7);
    CHECK (! k->minor);
}

#include "vocals/Feedback.h"

TEST_CASE ("Feedback: a held pure tone is a howl, a sung note with overtones is not", "[vocals]")
{
    constexpr double sr = 48000;
    constexpr int n = 4096;
    std::vector<float> tone (n), voice (n);
    for (int i = 0; i < n; ++i)
    {
        tone[static_cast<size_t> (i)] = .4f * static_cast<float> (std::sin (2 * 3.14159265358979 * 3094 * i / sr));
        double v = 0; // a voice-like note: 220 Hz and 12 overtones, a little noise
        for (int h = 1; h <= 12; ++h)
            v += .3 / h * std::sin (2 * 3.14159265358979 * 220 * h * i / sr);
        static unsigned seed = 1; // breath and room noise, as a real mic has (about -32 dB)
        seed = seed * 1664525u + 1013904223u;
        voice[static_cast<size_t> (i)] = static_cast<float> (v + .05 * ((seed >> 8) / 16777216.0 - .5));
    }
    const auto ht = bb::vocals::howl (tone.data(), n, sr);
    CHECK (std::abs (ht.freq - 3094) < 20);
    CHECK (ht.tonality > 400);
    bb::vocals::FeedbackWatch w;
    bool said = false;
    for (int i = 0; i < 4; ++i)
        said = w.update (ht, .25);
    CHECK (said);
    bb::vocals::FeedbackWatch w2;
    const auto hv = bb::vocals::howl (voice.data(), n, sr);
    bool said2 = false;
    for (int i = 0; i < 8; ++i)
        said2 = said2 || w2.update (hv, .25);
    CHECK_FALSE (said2);
}
