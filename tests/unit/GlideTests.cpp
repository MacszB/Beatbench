// Glide (model/Portamento.h): which notes connect, and the pitch and loudness that come out of the engine.
#include "dsp/PitchTrack.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Portamento.h"
#include "model/Project.h"
#include "sampler/SampleStore.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators_all.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace js = bb::js;
using bb::model::GlideLine;

namespace
{
juce::var note (double p, double s, double l) { return js::obj ({ { "p", p }, { "s", s }, { "l", l }, { "v", .8 } }); }

constexpr double sr = 48000;

// a project at 120 BPM (a step is 125 ms) with one dry channel and these notes
juce::var song (const juce::String& type, juce::Array<juce::var> notes, double glideMs)
{
    auto S = bb::model::blank (16, 120);
    auto ch = bb::model::mkCh (type);
    js::set (ch, "id", "lead");
    js::set (ch, "rev", 0.0);
    js::set (ch, "dly", 0.0);
    js::set (ch, "glide", bb::model::glideKnob (glideMs / 1000));
    js::set (S, "channels", juce::Array<juce::var> { ch });
    auto pat = bb::model::curPat (S);
    js::set (pat, "data", js::object());
    js::set (bb::model::cell (pat, "lead"), "notes", notes);
    return S;
}

std::vector<float> render (const juce::var& S)
{
    bb::engine::SongRenderOptions o;
    o.what = "pattern";
    o.sampleRate = sr;
    o.bypassDynamics = true;
    return bb::engine::renderSong (S, o).left;
}

double rms (const std::vector<float>& x, double from, double to)
{
    double e = 0;
    const auto a = static_cast<size_t> (from * sr), b = std::min (x.size(), static_cast<size_t> (to * sr));
    for (size_t i = a; i < b; ++i)
        e += x[i] * static_cast<double> (x[i]);
    return std::sqrt (e / static_cast<double> (b - a));
}

// the pitch in a stretch, looked for near a note (by the loudest partial within a few semitones)
double pitchNear (const std::vector<float>& x, double at, double lo, double hi, double window = .05)
{
    double best = 0, bestAt = 0;
    const auto a = static_cast<size_t> ((at - window / 2) * sr), n = static_cast<size_t> (window * sr);
    for (double p = lo; p <= hi; p += .05)
    {
        const double w = 2 * juce::MathConstants<double>::pi * 440 * std::pow (2.0, (p - 69) / 12) / sr;
        double re = 0, im = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const double h = .5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * static_cast<double> (i) / static_cast<double> (n));
            re += h * x[a + i] * std::cos (w * static_cast<double> (i));
            im += h * x[a + i] * std::sin (w * static_cast<double> (i));
        }
        if (const double m = re * re + im * im; m > best)
        {
            best = m;
            bestAt = p;
        }
    }
    return bestAt;
}
} // namespace

TEST_CASE ("Glide: which notes connect", "[glide]")
{
    // two that touch, one after a gap
    const GlideLine a ({ note (72, 4, 4), note (60, 0, 4), note (65, 12, 2) });
    REQUIRE (a.line().size() == 3);
    auto f = a.from (0, 60);
    CHECK (f.plays);
    CHECK_FALSE (f.connected);
    CHECK_FALSE (f.last);
    CHECK (f.cover == 8);
    CHECK (f.until == 4);
    f = a.from (4, 72);
    CHECK (f.connected);
    CHECK (f.before == 60);
    CHECK (f.last);
    CHECK (f.cover == 8);
    f = a.from (12, 65);
    CHECK_FALSE (f.connected);
    CHECK (f.cover == 14);
    // a short note over a held one: there and back
    const GlideLine b ({ note (60, 0, 12), note (63, 4, 2) });
    f = b.from (4, 63);
    CHECK (f.before == 60);
    CHECK (f.cover == 12);
    REQUIRE (f.returns.size() == 1);
    CHECK (f.returns[0].at == 6);
    CHECK (f.returns[0].pitch == 60);
    // a chord: its top note only; notes past the clip's end don't count
    const GlideLine c ({ note (60, 0, 4), note (67, 0, 4), note (64, 0, 4), note (72, 4, 4) }, 4);
    CHECK (c.line().size() == 1);
    CHECK (c.from (0, 67).plays);
    CHECK_FALSE (c.from (0, 60).plays);
    CHECK (c.from (0, 67).last);
    // off by default, and only for sounds with a pitch
    auto ch = bb::model::mkCh ("lead");
    CHECK (bb::model::glideOf (ch) == 0);
    js::set (ch, "glide", .5);
    CHECK (bb::model::glideOf (ch) == Catch::Approx (.25));
    CHECK (bb::model::glideLegato (ch));
    js::set (ch, "type", "kick");
    CHECK (bb::model::glideOf (ch) == 0);
}

TEST_CASE ("Glide: a lead slides from note to note in one sound", "[glide][engine]")
{
    // C4 for a beat, then G4 for a beat; 200 ms from one to the other
    const auto type = GENERATE_COPY (values<juce::String> ({ "lead", "real-violin" }));
    INFO (type);
    const auto S = song (type, { note (60, 0, 4), note (67, 4, 4) }, 200);
    const auto x = render (S);
    const double t0 = .02; // the render's lead-in
    CHECK (pitchNear (x, t0 + .35, 58, 69) == Catch::Approx (60).margin (.35));
    CHECK (pitchNear (x, t0 + .6, 58, 69) == Catch::Approx (63.5).margin (.9)); // half way
    CHECK (pitchNear (x, t0 + .85, 58, 69) == Catch::Approx (67).margin (.35));
    // the sound goes on through the change, and ends with the last note
    const double held = rms (x, t0 + .3, t0 + .45);
    CHECK (rms (x, t0 + .49, t0 + .53) > held * .4);
    CHECK (rms (x, t0 + 1.7, t0 + 1.9) < held * .05);
    // with a gap it starts on its own note
    const auto y = render (song (type, { note (60, 0, 2), note (67, 4, 4) }, 200));
    CHECK (pitchNear (y, t0 + .6, 58, 69) == Catch::Approx (67).margin (.35));
}

TEST_CASE ("Glide: a grace note goes back to the note it was played over", "[glide][engine]")
{
    const auto x = render (song ("lead", { note (60, 0, 12), note (63, 4, 2) }, 40));
    CHECK (pitchNear (x, .02 + .40, 58, 65) == Catch::Approx (60).margin (.3));
    CHECK (pitchNear (x, .02 + .65, 58, 65) == Catch::Approx (63).margin (.3));
    CHECK (pitchNear (x, .02 + 1.1, 58, 65) == Catch::Approx (60).margin (.3));
}

TEST_CASE ("Glide: a slow slide still lands on short notes", "[glide][engine]")
{
    // a whole second of glide, and notes of a quarter to half a second: each one is reached before the next
    const std::vector<std::array<double, 3>> tune { { 76, 0, 2 }, { 71, 2, 2 }, { 61, 4, 4 }, { 68, 8, 4 } };
    juce::Array<juce::var> notes;
    for (auto& n : tune)
        notes.add (note (n[0], n[1], n[2]));
    const auto x = render (song ("lead", notes, 1000));
    for (auto& n : tune)
    {
        INFO (n[0]);
        const double end = .02 + (n[1] + n[2]) * .125;
        CHECK (pitchNear (x, end - .025, 56, 80, .04) == Catch::Approx (n[0]).margin (.5));
    }
    // and back on the note it was played over
    const auto y = render (song ("lead", { note (60, 0, 8), note (65, 2, 2) }, 1000));
    CHECK (pitchNear (y, .02 + .47, 57, 68) == Catch::Approx (65).margin (.4));
    CHECK (pitchNear (y, .02 + .93, 57, 68) == Catch::Approx (60).margin (.4));
    CHECK (bb::model::glideWithin (.05, 1) == .05);
    CHECK (bb::model::glideWithin (1, .4) == Catch::Approx (.3));
}

TEST_CASE ("Glide: swing and a pattern without connected notes lose nothing", "[glide][engine]")
{
    // off: the same samples as a channel that has never heard of it
    auto S = song ("lead", { note (60, 0, 4), note (67, 4, 4), note (64, 5, 6) }, 0);
    const auto off = render (S);
    js::get (S, "channels")[0].getDynamicObject()->removeProperty ("glide");
    CHECK (off == render (S));
    // swung steps: one sound until the last note's end, no hole before a late note
    auto W = song ("lead", { note (60, 0, 1), note (62, 1, 1), note (64, 2, 1), note (65, 3, 1) }, 30);
    js::set (W, "swing", .6);
    const auto w = render (W);
    const double held = rms (w, .06, .12);
    for (double t = .06; t < .45; t += .02)
    {
        INFO (t);
        CHECK (rms (w, t, t + .02) > held * .25);
    }
}

TEST_CASE ("Glide: held keys slide, and go back when the top one is let go", "[glide][livemidi]")
{
    auto S = song ("lead", {}, 50);
    const auto ch = js::get (S, "channels")[0];
    bb::engine::VoiceContext cx;
    cx.sampleRate = sr;
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = bb::engine::VoiceContext::makeNoise (sr, cx.random);
    mixer.sync (S, 0, true);
    bb::engine::VoiceMixer voices (mixer, cx, bb::model::SoundCatalog::builtIn());
    voices.setProject (S);
    std::vector<float> l (static_cast<size_t> (sr * 2)), r (l.size());
    int pos = 0;
    const auto run = [&] (double seconds)
    {
        const int end = pos + static_cast<int> (sr * seconds);
        float* out[] = { l.data(), r.data() };
        for (; pos < end; pos += bb::dsp::quantum)
            voices.renderQuantum (out, pos, bb::dsp::quantum);
    };
    voices.liveOn (ch, 60, .8, 1, mixer.time());
    run (.3);
    voices.liveOn (ch, 65, .8, 2, mixer.time());
    CHECK (voices.activeVoices() == 1);
    run (.3);
    voices.liveOff (2, mixer.time());
    run (.3);
    CHECK (voices.liveNotes() == 1);
    voices.liveOff (1, mixer.time());
    CHECK (voices.liveNotes() == 0);
    run (.9);
    CHECK (voices.activeVoices() == 0);
    CHECK (pitchNear (l, .22, 58, 67) == Catch::Approx (60).margin (.3));
    CHECK (pitchNear (l, .52, 58, 67) == Catch::Approx (65).margin (.3));
    // back on the first note exactly: where a note held all along is then (a longer stretch: this lead's two
    // detuned oscillators beat, which moves the peak of a short one)
    const auto plain = render (song ("lead", { note (60, 0, 16) }, 50));
    const double there = pitchNear (plain, .02 + .78, 58, 67, .2), back = pitchNear (l, .78, 58, 67, .2);
    INFO ("plain " << there << ", let go " << back);
    CHECK (there == Catch::Approx (60).margin (.15));
    CHECK (back == Catch::Approx (there).margin (.11));
}

TEST_CASE ("Glide: an 808 and a sampler start each note anew, on the way from the last one", "[glide][engine][sampler]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-glide", "");
    auto& store = bb::sampler::SampleStore::shared();
    const auto before = store.folder();
    store.setFolder (dir);
    // two seconds of a sine on C4, as a sample whose own note is C4
    std::vector<float> tone (static_cast<size_t> (sr * 2));
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = .5f * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * 261.6256 * static_cast<double> (i) / sr));
    const auto sid = store.store ({ tone }, sr, "C4");

    for (const bool sampler : { true, false })
    {
        INFO ((sampler ? "sampler" : "808"));
        const double lo = sampler ? 60 : 36, hi = lo + 7;
        auto S = song (sampler ? "lead" : "long-808", { note (lo, 0, 4), note (hi, 4, 4) }, 200);
        if (sampler)
        {
            auto c = bb::model::mkSampler (sid, "C4");
            js::set (c, "id", "lead");
            js::set (c, "rev", 0.0);
            js::set (c, "dly", 0.0);
            js::set (js::get (c, "smp"), "root", 60);
            js::set (c, "glide", bb::model::glideKnob (.2));
            js::set (S, "channels", juce::Array<juce::var> { c });
        }
        CHECK_FALSE (bb::model::glideLegato (js::get (S, "channels")[0]));
        const auto x = render (S);
        const double w = sampler ? .05 : .1; // (a low note needs longer to tell its pitch)
        CHECK (pitchNear (x, .02 + .4, lo - 2, hi + 2, w) == Catch::Approx (lo).margin (.4));
        // half way there; an 808 has a pitch drop of its own as it starts, so against the same note on its own
        js::set (js::get (S, "channels")[0], "glide", 0.0);
        js::set (bb::model::cell (bb::model::curPat (S), "lead"), "notes", juce::Array<juce::var> { note (hi, 4, 4) });
        const auto plain = render (S);
        const double mid = pitchNear (x, .02 + .6, lo - 2, hi + 8, w), own = pitchNear (plain, .02 + .6, lo - 2, hi + 8, w);
        INFO ("gliding " << mid << ", without " << own);
        CHECK (own - mid == Catch::Approx (3.5).margin (1));
        CHECK (pitchNear (x, .02 + .85, lo - 2, hi + 2, w) == Catch::Approx (hi).margin (.4));
        CHECK (rms (x, .02 + .55, .02 + .75) > rms (x, .02 + .3, .02 + .45) * .5); // it is heard
    }
    // chopped into slices, a sampler's notes pick slices: no glide
    auto c = bb::model::mkSampler (sid, "C4");
    js::set (c, "glide", .5);
    CHECK (bb::model::glideOf (c) > 0);
    js::set (js::get (c, "smp"), "sl", js::obj ({ { "on", true } }));
    CHECK (bb::model::glideOf (c) == 0);
    store.setFolder (before);
    dir.deleteRecursively();
}

TEST_CASE ("Voices: a channel deleted while it sounds rings out safely, and then its strip goes", "[engine][mixer]")
{
    // (a new empty project or a deleted channel used to free the strip under its last notes: a crash)
    auto S = song ("lead", {}, 50);
    const auto ch = js::get (S, "channels")[0];
    const auto id = js::get (ch, "id").toString();
    bb::engine::VoiceContext cx;
    cx.sampleRate = sr;
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = bb::engine::VoiceContext::makeNoise (sr, cx.random);
    mixer.sync (S, 0, true);
    bb::engine::VoiceMixer voices (mixer, cx, bb::model::SoundCatalog::builtIn());
    voices.setProject (S);
    std::vector<float> l (static_cast<size_t> (sr * 4)), r (l.size());
    int pos = 0;
    const auto run = [&] (double seconds)
    {
        const int end = pos + static_cast<int> (sr * seconds);
        float* out[] = { l.data(), r.data() };
        for (; pos < end; pos += bb::dsp::quantum)
            voices.renderQuantum (out, pos, bb::dsp::quantum);
    };
    run (.3); // (a new strip's sends settle: a note in its first moment would still be in the echo)
    voices.liveOn (ch, 60, .8, 1, mixer.time());
    run (.3);
    REQUIRE (voices.activeVoices() == 1);
    auto empty = js::deepCopy (S);
    js::get (empty, "channels").getArray()->clear();
    voices.setProject (empty);
    mixer.sync (empty, mixer.time(), true);
    CHECK (mixer.findStrip (id) != nullptr); // its note still sounds into it
    run (.3);
    float late = 0;
    for (int i = pos - static_cast<int> (sr * .05); i < pos; ++i)
        late = std::max (late, std::abs (l[static_cast<size_t> (i)]));
    CHECK (late < 1e-3f); // faded out
    voices.liveOff (1, mixer.time());
    run (1.5);
    REQUIRE (voices.activeVoices() == 0);
    mixer.sync (empty, mixer.time(), true);
    CHECK (mixer.findStrip (id) == nullptr); // and gone
}
