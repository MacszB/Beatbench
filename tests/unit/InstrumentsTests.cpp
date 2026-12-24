// The recorded (organic) instruments: the list, the recordings behind it, the voice that plays them.
#include "app/StutterWatch.h"
#include "engine/Instruments.h"
#include "engine/RenderOne.h"
#include "io/UpdateCheck.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace js = bb::js;
using bb::engine::Instruments;
using bb::model::SoundCatalog, bb::model::SoundNature;

namespace
{
double rms (const std::vector<float>& x, double from, double to, double sr = 44100)
{
    double s = 0;
    const auto a = static_cast<size_t> (from * sr), b = std::min (x.size(), static_cast<size_t> (to * sr));
    for (size_t i = a; i < b; ++i)
        s += x[i] * x[i];
    return std::sqrt (s / static_cast<double> (std::max<size_t> (1, b - a)));
}
// how strongly a frequency is there (Goertzel over a window)
double tone (const std::vector<float>& x, double f, double from, double to, double sr = 44100)
{
    double re = 0, im = 0;
    const auto a = static_cast<size_t> (from * sr), b = std::min (x.size(), static_cast<size_t> (to * sr));
    for (size_t i = a; i < b; ++i)
    {
        const double w = .5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * static_cast<double> (i - a) / static_cast<double> (b - a));
        re += x[i] * w * std::cos (2 * juce::MathConstants<double>::pi * f * static_cast<double> (i) / sr);
        im += x[i] * w * std::sin (2 * juce::MathConstants<double>::pi * f * static_cast<double> (i) / sr);
    }
    return std::sqrt (re * re + im * im) / static_cast<double> (b - a);
}
} // namespace

TEST_CASE ("Organic sounds: each has its recordings, in a category that exists", "[organic]")
{
    const auto& c = SoundCatalog::builtIn();
    auto& store = Instruments::shared();
    REQUIRE (store.count() > 0);
    int organic = 0, vocals = 0, zones = 0;
    juce::StringArray names;
    for (auto& s : c.all())
    {
        INFO (s.id);
        CHECK_FALSE (names.contains (s.name, true)); // the assistant and projects find sounds by name
        names.add (s.name);
        if (s.engine != "real")
            continue;
        organic += s.organic() ? 1 : 0;
        vocals += s.organic() ? 0 : 1;
        CHECK (std::any_of (c.categories().begin(), c.categories().end(), [&s] (auto& k) { return k.name == s.cat && k.kind == s.kind; }));
        CHECK (s.gain > .01);
        auto* z = js::get (s.params, "z").getArray();
        REQUIRE (z != nullptr);
        REQUIRE_FALSE (z->isEmpty());
        for (auto& one : *z)
        {
            ++zones;
            const auto data = store.find (one[3].toString());
            INFO (one[3].toString());
            REQUIRE (data != nullptr);
            CHECK (data->sampleRate == 44100);
            CHECK (data->length() > 1500);
            if (js::get (s.params, "play").toString() == "hold")
            {
                CHECK (static_cast<double> (one[5]) <= data->length() / 44100.0 + 1e-3);
                CHECK (static_cast<double> (one[5]) - static_cast<double> (one[4]) > .1);
            }
        }
    }
    CHECK (organic >= 100);
    CHECK (vocals >= 150);
    CHECK (zones == store.count()); // nothing in the pack that no sound plays
    CHECK (store.bytesHeld() < 165u * 1024 * 1024); // those a project doesn't use make room
}

TEST_CASE ("SoundCatalog: synthetic and organic lists", "[organic][model]")
{
    const auto& c = SoundCatalog::builtIn();
    size_t s = 0, o = 0;
    for (auto& k : c.categories())
    {
        s += c.inCategory (k.name, SoundNature::synthetic).size();
        o += c.inCategory (k.name, SoundNature::organic).size();
    }
    CHECK (s + o == c.all().size());
    for (auto* x : c.search ("piano", 50, SoundNature::organic))
        CHECK (x->organic());
    for (auto* x : c.search ("piano", 50, SoundNature::synthetic))
        CHECK_FALSE (x->organic());
    REQUIRE_FALSE (c.search ("steinway").empty());
    CHECK (c.search ("steinway").front()->id == "real-grand");
    CHECK (c.search ("keys: piano", 50, SoundNature::organic).size() >= 3);
}

TEST_CASE ("Organic voices: in tune, held as long as the note, silent after it", "[organic][engine]")
{
    bb::engine::RenderOneOptions o;
    o.sampleRate = 44100;
    o.seconds = 6;
    o.duration = 4;
    o.step = false;
    o.velocity = .8;
    for (juce::String id : { "real-celli", "real-realflute", "real-organ" })
        for (double p : { 60.0, 65.0 })
        {
            INFO (id << " " << p);
            o.pitch = p;
            const auto x = bb::engine::renderOne (id, o);
            const double f = 440 * std::pow (2.0, (p - 69) / 12);
            // still going late in the note (its loop repeats), gone soon after
            const double early = rms (x, .5, 1.0), late = rms (x, 3.3, 3.9);
            CHECK (early > .005);
            CHECK (late > early * .4);
            CHECK (rms (x, 5.3, 6.0) < early * .01);
            // its own note, not the ones beside it
            const double at = std::max (tone (x, f, .5, 1.5), tone (x, 2 * f, .5, 1.5));
            CHECK (at > 3 * std::max (tone (x, f * 1.0595, .5, 1.5), tone (x, 2 * f * 1.0595, .5, 1.5)));
            CHECK (at > 3 * std::max (tone (x, f / 1.0595, .5, 1.5), tone (x, 2 * f / 1.0595, .5, 1.5)));
        }
    // let go early, a piano's note stops; the rack's steps let it ring a moment
    o.pitch = 60;
    o.duration = .2;
    const auto cut = bb::engine::renderOne ("real-grand", o);
    CHECK (rms (cut, 1.0, 2.0) < rms (cut, .02, .2) * .01);
    o.step = true;
    const auto ring = bb::engine::renderOne ("real-grand", o);
    CHECK (rms (ring, .6, 1.1) > rms (ring, .02, .2) * .05);
}

TEST_CASE ("Organic drums: a sound's recordings take turns", "[organic][engine]")
{
    // four hits from one voice context: not the same recording twice running, the first again on the fifth
    bb::engine::VoiceContext cx;
    cx.sampleRate = 44100;
    cx.noise = bb::engine::VoiceContext::makeNoise (44100, cx.random);
    auto ch = bb::model::mkCh ("real-snaretight");
    std::vector<std::vector<float>> hits;
    for (int i = 0; i < 5; ++i)
    {
        bb::engine::NoteTrigger n;
        n.time = 0;
        n.duration = .1;
        n.velocity = .9;
        n.step = true;
        auto v = bb::engine::makeVoice (ch, n, 0, cx);
        REQUIRE (v != nullptr);
        std::vector<float> x (128 * 80, 0.0f);
        for (size_t k = 0; k < x.size(); k += 128)
            v->process (x.data() + k, 128);
        hits.push_back (std::move (x));
    }
    for (size_t i = 0; i + 1 < hits.size(); ++i)
        CHECK (hits[i] != hits[i + 1]);
    CHECK (hits[0] == hits[4]);
}

TEST_CASE ("Instruments::prepare decodes what a project plays", "[organic][engine]")
{
    auto S = bb::model::blank (16, 120);
    js::get (S, "channels").getArray()->add (bb::model::mkCh ("real-ocean"));
    auto& store = Instruments::shared();
    store.prepare (S);
    store.finish();
    const auto before = store.bytesHeld();
    REQUIRE (store.find ("ocean/00.ogg") != nullptr); // ready: nothing more to decode
    CHECK (store.bytesHeld() == before);
    CHECK (store.find ("no/such.ogg") == nullptr);
    store.close(); // and it can start again after that
    js::get (S, "channels").getArray()->add (bb::model::mkCh ("real-gong"));
    store.prepare (S);
    store.finish();
    CHECK (store.bytesHeld() > before);
    store.close();
}

TEST_CASE ("Update check: versions and GitHub's answer", "[updates]")
{
    using namespace bb::io;
    CHECK (newerVersion ("v0.1.6", "0.1.5"));
    CHECK (newerVersion ("0.1.10", "0.1.9"));
    CHECK (newerVersion ("v1.0", "0.9.9"));
    CHECK_FALSE (newerVersion ("v0.1.5", "0.1.5"));
    CHECK_FALSE (newerVersion ("0.1", "0.1.0"));
    CHECK_FALSE (newerVersion ("v0.1.4", "0.1.5"));
    CHECK_FALSE (newerVersion ("nonsense", "0.1.5"));
    CHECK_FALSE (newerVersion ("v0.2.0-beta", "0.1.5"));
    CHECK (versionIn (R"({"tag_name":"v0.1.6","html_url":"https://example.com"})").value_or ("") == "0.1.6");
    CHECK_FALSE (versionIn (R"({"message":"Not Found"})").has_value());
    CHECK_FALSE (versionIn ("<html>").has_value());
    CHECK_FALSE (versionIn (R"({"tag_name":"v0.1.6 <script>"})").has_value());
}

TEST_CASE ("StutterWatch: more room, less drawing, then a word about the computer", "[ui]")
{
    using W = bb::app::StutterWatch;
    W w;
    CHECK (w.check (3000, 0, true, false, false) == W::Do::nothing);
    CHECK (w.check (4000, 50, true, false, false) == W::Do::nothing); // too soon to look
    CHECK (w.check (5100, 50, true, false, false) == W::Do::stable);
    CHECK (w.check (7200, 60, true, true, false) == W::Do::light);
    CHECK (w.check (9300, 70, true, true, true) == W::Do::nothing); // once can be chance
    CHECK (w.check (11400, 80, true, true, true) == W::Do::tooBusy);
    CHECK (w.check (13500, 90, true, true, true) == W::Do::nothing); // said already
    CHECK (w.check (15600, 91, true, true, true) == W::Do::nothing); // better
    CHECK (w.check (320000, 100, true, true, true) == W::Do::nothing);
    CHECK (w.check (322100, 110, true, true, true) == W::Do::tooBusy); // five minutes later it may say so again
    CHECK (w.check (330000, 500, false, false, false) == W::Do::nothing); // not playing
}

// Asks GitHub for real, so it only runs by name: bb-tests "[network]"
TEST_CASE ("Update check: GitHub answers with a version", "[.][network]")
{
    juce::String version;
    const auto r = bb::io::latestVersion (version);
    INFO (r.getErrorMessage());
    REQUIRE (r.wasOk());
    INFO (version);
    CHECK (bb::io::newerVersion (version, "0.0.1"));
}

TEST_CASE ("The vocal library: words to drop in, chops that play in tune", "[organic][vocals]")
{
    const auto& c = SoundCatalog::builtIn();
    CHECK (c.inCategory ("Vocal Words").size() >= 100);
    CHECK (c.inCategory ("Vocal Chops").size() >= 30);
    CHECK (c.inCategory ("Vocal Words", SoundNature::organic).empty()); // (a voice model says them)
    for (auto* word : { "vox-word-system", "vox-word-control", "vox-word-systemcontrol", "vox-sung-ah" })
        REQUIRE (c.find (word) != nullptr);
    CHECK (c.search ("control").front()->name.startsWith ("Control"));

    // a sung chop is on the note it is given
    for (auto [note, hz] : { std::pair { 60, 261.63 }, std::pair { 67, 392.0 } })
    {
        bb::engine::RenderOneOptions o;
        o.pitch = note;
        o.duration = 1;
        o.seconds = 1.2;
        o.step = false;
        const auto x = bb::engine::renderOne ("vox-sung-ah", o);
        REQUIRE (rms (x, .2, .8) > .005);
        const auto at = tone (x, hz, .15, .6);
        CHECK (at > 3 * tone (x, hz * 1.06, .15, .6));
        CHECK (at > 3 * tone (x, hz / 1.06, .15, .6));
    }
}
