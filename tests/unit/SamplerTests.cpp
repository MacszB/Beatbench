#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerTools.h"
#include "sampler/SamplerVoice.h"
#include "sampler/Stretch.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <functional>

using namespace bb;

namespace
{
struct TempStore
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-sampler-test", "");
    sampler::SampleStore store { dir };
    ~TempStore() { dir.deleteRecursively(); }
};

std::vector<float> tone (int n, double f, double sr)
{
    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = .5f * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * f * i / sr));
    return x;
}

// every graph of the note, each into its own buffer, for `samples` samples from time 0
std::vector<std::vector<float>> render (sampler::SamplerNote& n, int samples)
{
    std::vector<std::vector<float>> out;
    for (auto& g : n.graphs)
    {
        std::vector<float> y (static_cast<size_t> (samples), 0.0f);
        for (int i = 0; i < samples; i += dsp::quantum)
            g->process (y.data() + i, std::min (dsp::quantum, samples - i));
        out.push_back (std::move (y));
    }
    return out;
}

int lastSound (const std::vector<float>& y)
{
    for (int i = static_cast<int> (y.size()); --i >= 0;)
        if (std::abs (y[static_cast<size_t> (i)]) > 1e-5f)
            return i;
    return -1;
}

const double velGain85 = (.3 + .7 * .85) / .93;
} // namespace

TEST_CASE ("a sampler note at its root plays the sample as it is", "[sampler]")
{
    TempStore t;
    const auto x = tone (24000, 441, 48000);
    const auto sid = t.store.store ({ x }, 48000, "Tone");
    const auto ch = model::mkSampler (sid, "Tone");
    auto n = sampler::makeNote (ch, 0, std::nullopt, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    REQUIRE (n->graphs.size() == 1);
    CHECK (std::abs (n->end - .5) < 1e-9); // a one-shot plays to its end
    const auto y = render (*n, 26000)[0];
    // past the 1.5 ms fade-in and before the 3 ms fade-out, the sample times the velocity gain
    double worst = 0;
    const auto ints = sampler::SampleStore::toInt16 (x);
    for (int i = 200; i < 23800; ++i)
        worst = std::max (worst, std::abs (y[static_cast<size_t> (i)] - ints[static_cast<size_t> (i)] / 32768.0 * velGain85));
    CHECK (worst < 1e-5);
    CHECK (lastSound (y) < 24000);
}

TEST_CASE ("a sampler note an octave up plays twice as fast", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (24000, 441, 48000) }, 48000, "Tone");
    const auto ch = model::mkSampler (sid, "Tone");
    auto n = sampler::makeNote (ch, 0, 72.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    CHECK (n->rate == 2);
    const auto y = render (*n, 26000)[0];
    CHECK (std::abs (lastSound (y) - 12000) < 10);
}

TEST_CASE ("slices play on notes from the root up", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (24000, 441, 48000) }, 48000, "Tone");
    auto ch = model::mkSampler (sid, "Tone");
    auto smp = js::get (ch, "smp");
    auto sl = js::get (smp, "sl");
    js::set (sl, "on", true);
    js::set (sl, "pts", juce::Array<juce::var> { .25 });
    auto first = sampler::makeNote (ch, 0, 60.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    auto second = sampler::makeNote (ch, 0, 61.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (first.has_value());
    REQUIRE (second.has_value());
    CHECK (std::abs (first->b - .125) < 1e-9);
    CHECK (std::abs (second->a - .125) < 1e-9);
    CHECK (std::abs (second->end - .375) < 1e-9);
    CHECK (! sampler::makeNote (ch, 0, 62.0, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store).has_value());
}

TEST_CASE ("a stereo sample plays each side on its own", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (4800, 441, 48000), tone (4800, 882, 48000) }, 48000, "Two");
    auto n = sampler::makeNote (model::mkSampler (sid, "Two"), 0, std::nullopt, .2, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    REQUIRE (n->graphs.size() == 2);
    const auto y = render (*n, 4800);
    CHECK (std::abs (y[0][1000] - y[1][1000]) > .01f);
}

TEST_CASE ("a looped note with the envelope holds, then releases", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (4800, 441, 48000) }, 48000, "Loop");
    auto ch = model::mkSampler (sid, "Loop");
    auto smp = js::get (ch, "smp");
    js::set (smp, "loop", true);
    js::set (js::get (smp, "env"), "on", true);
    js::set (js::get (smp, "env"), "r", .1);
    auto n = sampler::makeNote (ch, 0, std::nullopt, 1.0, .85, 0, std::nullopt, 0, 48000, 120, {}, t.store);
    REQUIRE (n.has_value());
    CHECK (n->loop);
    CHECK (std::abs (n->end - 1.1) < 1e-9);
    const auto y = render (*n, 60000)[0];
    CHECK (std::abs (y[static_cast<size_t> (48000 * .8)]) + std::abs (y[static_cast<size_t> (48000 * .8) + 27]) > .05f); // still sounding long after the 0.1 s sample
    CHECK (lastSound (y) < 48000 * 1.1 + 10);
}

TEST_CASE ("a song with a sampler channel renders through the shared store", "[sampler]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-sampler-song", "");
    auto& store = sampler::SampleStore::shared();
    const auto before = store.folder();
    store.setFolder (dir);
    const auto sid = store.store ({ tone (9600, 441, 48000) }, 48000, "Hit");
    auto S = model::blank (16, 120);
    auto c = model::mkSampler (sid, "Hit");
    js::get (S, "channels").getArray()->add (c);
    auto p = model::curPat (S);
    auto cell = model::cell (p, js::get (c, "id").toString());
    auto* steps = js::get (cell, "steps").getArray();
    REQUIRE (steps != nullptr);
    steps->set (0, 1);
    steps->set (8, 1);
    js::set (S, "mode", "pat");
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.sampleRate = 48000;
    o.tail = false;
    const auto r = engine::renderSong (S, o);
    float peak = 0;
    for (auto v : r.left)
        peak = std::max (peak, std::abs (v));
    CHECK (r.voicesPlayed >= 2);
    CHECK (peak > .05f);
    store.setFolder (before);
    dir.deleteRecursively();
}

#include "sampler/Stretch.h"

TEST_CASE ("a stretch keeps the pitch and changes the length", "[sampler]")
{
    const double sr = 44100;
    const auto x = tone (44100, 440, sr);
    const auto y = sampler::StretchCache::stretch ({ &x }, 2, sr);
    REQUIRE (y.size() == 1);
    CHECK (y[0].size() == 88200);
    // count upward zero crossings over the middle second: about 440
    int crossings = 0;
    for (size_t i = 22051; i < 66150; ++i)
        crossings += (y[0][i - 1] <= 0 && y[0][i] > 0) ? 1 : 0;
    CHECK (std::abs (crossings - 440) <= 6);
}

TEST_CASE ("a sample fitted to the tempo is stretched to the beats", "[sampler]")
{
    TempStore t;
    // 1.5 s fitted to 4 beats at 120 BPM: 2 s
    const auto sid = t.store.store ({ tone (66150, 441, 44100) }, 44100, "Loop");
    auto ch = model::mkSampler (sid, "Loop");
    auto smp = js::get (ch, "smp");
    js::set (js::get (smp, "fit"), "beats", 4);
    auto first = sampler::smpPlay (ch, 120, t.store);
    REQUIRE (first.has_value());
    // while the stretch is made, the sample stands in, sped down to fit
    CHECK (std::abs (first->D - 1.5) < 1e-6);
    CHECK (std::abs (first->rate0 - 1.5 / 2) < 1e-3);
    sampler::StretchCache::shared().waitForAll();
    auto ready = sampler::smpPlay (ch, 120, t.store);
    REQUIRE (ready.has_value());
    CHECK (std::abs (ready->D - 2) < .01);
    CHECK (std::abs (ready->rate0 - 1) < 1e-9);
    // a new pitch while its stretch is being made: heard at once, at the speed of the tempo (only the
    // length waits for the stretch)
    const auto second = [&] (double bpm) { auto n = sampler::makeNote (ch, 0, 60.0, 1, .85, 0, std::nullopt, 0, 44100, bpm, {}, t.store); REQUIRE (n.has_value()); return n->rate; };
    js::set (ch, "tune", 12);
    CHECK (std::abs (second (120) - 2) < 1e-6);
    sampler::StretchCache::shared().waitForAll();
    CHECK (std::abs (second (120) - 2) < 1e-6);
    js::set (ch, "tune", 0);
    // resample mode needs no stretch: the speed fits it
    js::set (js::get (smp, "fit"), "mode", "resample");
    auto rs = sampler::smpPlay (ch, 120, t.store);
    CHECK (std::abs (rs->rate0 - .75) < 1e-9);
}

namespace
{
// how far two renders are apart, relative to the first (0: the same)
double difference (const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)
{
    double d = 0, e = 0;
    for (size_t i = from; i < to; ++i)
    {
        const double x = i < a.size() ? a[i] : 0, y = i < b.size() ? b[i] : 0;
        d += (x - y) * (x - y);
        e += x * x;
    }
    return std::sqrt (d / std::max (1e-12, e));
}
double level (const std::vector<float>& x, double from, double to, double sr = 48000)
{
    double e = 0;
    const auto a = static_cast<size_t> (from * sr), b = std::min (x.size(), static_cast<size_t> (to * sr));
    for (size_t i = a; i < b; ++i)
        e += static_cast<double> (x[i]) * x[i];
    return b > a ? std::sqrt (e / static_cast<double> (b - a)) : 0;
}
// a sound that is different everywhere: a note that rises, fading away, over two seconds
std::vector<float> riser (double sr = 48000)
{
    std::vector<float> x (static_cast<size_t> (sr * 2));
    double ph = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double> (i) / sr;
        ph += 2 * juce::MathConstants<double>::pi * (200 + 300 * t) / sr;
        x[i] = static_cast<float> (.6 * std::exp (-t * .8) * std::sin (ph));
    }
    return x;
}
} // namespace

TEST_CASE ("every sampler control changes what a note sounds like", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ riser() }, 48000, "Riser");
    const auto base = model::mkSampler (sid, "Riser");
    const auto play = [&] (const juce::var& ch, double dur = .3, std::optional<double> pitch = {}, sampler::NoteOptions o = {})
    { return sampler::renderNote (ch, pitch, dur, .9, 48000, 120, o, t.store).first; };
    const auto plain = play (base);
    const auto with = [&] (std::vector<std::pair<const char*, juce::var>> settings)
    {
        auto ch = js::deepCopy (base);
        auto m = js::get (ch, "smp");
        for (auto& [k, v] : settings)
        {
            const juce::String key (k);
            if (key == "tune")
                js::set (ch, "tune", v);
            else if (key.containsChar ('.'))
                js::set (js::get (m, key.upToFirstOccurrenceOf (".", false, false)), key.fromFirstOccurrenceOf (".", false, false), v);
            else
                js::set (m, key, v);
        }
        return ch;
    };
    struct Case { const char* what; std::vector<std::pair<const char*, juce::var>> set; };
    const std::vector<Case> cases {
        { "start", { { "s", .25 } } }, { "end", { { "e", .5 } } }, { "fade in", { { "fi", .5 } } }, { "fade out", { { "fo", .8 } } }, { "reverse", { { "rev", true } } },
        { "normalize", { { "norm", true } } }, { "volume", { { "gain", -6.0 } } }, { "tune", { { "tune", 5 } } }, { "fine tune", { { "fine", 40 } } }, { "root note", { { "root", 48 } } },
        { "envelope", { { "env.on", true } } }, { "low-pass", { { "flt.type", "lp" }, { "flt.cut", .3 } } }, { "high-pass", { { "flt.type", "hp" }, { "flt.cut", .5 } } },
        { "band-pass", { { "flt.type", "bp" }, { "flt.cut", .4 } } }, { "fit, like a record", { { "fit.beats", 8 }, { "fit.mode", "resample" } } } };
    for (auto& c : cases)
    {
        INFO (c.what);
        CHECK (difference (plain, play (with (c.set), .3, 60), 0, 96000) > .1);
    }
    // each slider of the envelope, and the filter's resonance
    const auto env = [&] (const char* k, double v) { return with ({ { "env.on", true }, { "env.a", .01 }, { "env.d", .1 }, { "env.s", .5 }, { "env.r", .2 }, { k, v } }); };
    CHECK (level (play (env ("env.a", .3), .5), 0, .05) < level (play (env ("env.a", .01), .5), 0, .05) * .4);
    CHECK (level (play (env ("env.d", 2.0), .5), .3, .4) > level (play (env ("env.d", .1), .5), .3, .4) * 1.3);
    CHECK (level (play (env ("env.s", 1.0), .5), .4, .5) > level (play (env ("env.s", .25), .5), .4, .5) * 2);
    CHECK (level (play (env ("env.r", .6), .5), .6, .7) > level (play (env ("env.r", .05), .5), .6, .7) + .02);
    CHECK (difference (play (with ({ { "flt.type", "lp" }, { "flt.cut", .5 }, { "flt.res", 0.0 } })), play (with ({ { "flt.type", "lp" }, { "flt.cut", .5 }, { "flt.res", 1.0 } })), 0, 60000) > .1);
    // held: the loop sounds on after the sample would have ended, and stops with the note
    const auto loop = with ({ { "loop", true }, { "la", .1 }, { "lb", .3 } });
    CHECK (level (play (loop, 4), 3, 3.9) > .05);
    CHECK (level (play (loop, 1), 1.1, 1.5) < 1e-4);
    // chopped: Play plays all of it, a key one slice
    auto chopped = with ({ { "sl.on", true }, { "sl.n", 4 } });
    auto m = js::get (chopped, "smp");
    sampler::autoSlice (m, 120, t.store);
    sampler::NoteOptions whole;
    whole.whole = true;
    CHECK (difference (plain, play (chopped, .3, {}, whole), 0, 90000) < .001);
    CHECK (level (play (chopped, .3, 61), .6, .9) < 1e-4);
    CHECK (level (play (chopped, .3, 61), .1, .4) > .05);
}

TEST_CASE ("a loop crossfade joins a loop up, also one that starts where the sample does", "[sampler]")
{
    TempStore t;
    const auto sid = t.store.store ({ riser() }, 48000, "Riser");
    for (const double start : { 0.0, .3 })
    {
        const auto jump = [&] (double xf)
        {
            auto ch = model::mkSampler (sid, "Riser");
            auto m = js::get (ch, "smp");
            js::set (m, "loop", true);
            js::set (m, "la", start);
            js::set (m, "lb", .5013);
            js::set (m, "xf", xf);
            const auto y = sampler::renderNote (ch, std::nullopt, 3, .9, 48000, 120, {}, t.store).first;
            // the sharpest bend in the wave (a click), away from the note's own start and end
            float worst = 0;
            for (size_t i = 4800; i < 48000 * 28 / 10; ++i)
                worst = std::max (worst, std::abs (y[i + 1] - 2 * y[i] + y[i - 1]));
            return worst;
        };
        INFO ("loop from " << start << ": without " << jump (0) << ", with " << jump (.1));
        CHECK (jump (.1) < jump (0) * .25);
    }
}

TEST_CASE ("an edit saved to a new channel sounds the same there", "[sampler]")
{
    TempStore t;
    const auto x = riser();
    std::vector<float> right (x.size());
    for (size_t i = 0; i < x.size(); ++i)
        right[i] = x[x.size() - 1 - i] * .5f;
    const auto sid = t.store.store ({ x, right }, 48000, "Riser");
    struct Case { const char* what; std::function<void (juce::var& ch, juce::var& m)> set; double dur; std::optional<double> pitch; };
    const auto env = [] (juce::var& m) { js::set (js::get (m, "env"), "on", true); js::set (js::get (m, "env"), "a", .05); js::set (js::get (m, "env"), "s", .6); };
    const std::vector<Case> cases {
        { "nothing", [] (auto&, auto&) {}, .3, {} },
        { "trim, fades, reverse", [] (auto&, auto& m) { js::set (m, "s", .2); js::set (m, "e", .7); js::set (m, "fi", .1); js::set (m, "fo", .2); js::set (m, "rev", true); }, .3, {} },
        { "tuned", [] (auto& ch, auto& m) { js::set (ch, "tune", -3); js::set (m, "fine", 25); }, .3, {} },
        { "another note", [] (auto&, auto& m) { js::set (m, "s", .1); js::set (m, "root", 57); }, .3, 64 },
        { "much louder", [] (auto&, auto& m) { js::set (m, "gain", 12); }, .3, {} },
        { "normalized and filtered", [] (auto&, auto& m) { js::set (m, "norm", true); js::set (js::get (m, "flt"), "type", "lp"); js::set (js::get (m, "flt"), "cut", .45); }, .3, {} },
        { "envelope", [env] (auto&, auto& m) { js::set (m, "s", .1); env (m); }, .4, {} },
        { "stretched to the tempo", [] (auto&, auto& m) { js::set (js::get (m, "fit"), "beats", 6); }, .3, {} },
        { "stretched and tuned", [] (auto& ch, auto& m) { js::set (ch, "tune", 4); js::set (js::get (m, "fit"), "beats", 3); }, .3, {} },
        { "like a record", [] (auto&, auto& m) { js::set (js::get (m, "fit"), "beats", 6); js::set (js::get (m, "fit"), "mode", "resample"); }, .3, {} },
        { "looped", [] (auto&, auto& m) { js::set (m, "s", .1); js::set (m, "loop", true); js::set (m, "la", .3); js::set (m, "lb", .6); js::set (m, "xf", .05); }, 2.5, {} },
        { "chopped", [&t] (auto&, auto& m) { js::set (m, "s", .1); js::set (js::get (m, "sl"), "on", true); js::set (js::get (m, "sl"), "n", 4); sampler::autoSlice (m, 120, t.store); }, .3, 62 },
    };
    for (auto& c : cases)
    {
        auto ch = model::mkSampler (sid, "Riser");
        auto m = js::get (ch, "smp");
        c.set (ch, m);
        const auto saved = sampler::saveEdit (ch, 120, "Riser edit", t.store);
        INFO (c.what);
        REQUIRE (saved.has_value());
        auto n = js::deepCopy (ch);
        js::set (n, "smp", saved->smp);
        js::set (n, "tune", 0);
        const auto play = [&] (const juce::var& q) { return sampler::renderNote (q, c.pitch, c.dur, .85, 48000, 120, {}, t.store); };
        play (ch); // (asks for a stretch)
        sampler::StretchCache::shared().waitForAll();
        const auto a = play (ch), b = play (n);
        REQUIRE (a.first.size() > 4800);
        const double dl = difference (a.first, b.first, 0, a.first.size()), dr = difference (a.second, b.second, 0, a.second.size());
        INFO ("left " << dl << ", right " << dr << ", " << a.first.size() << " against " << b.first.size() << " samples");
        CHECK (dl < .03);
        CHECK (dr < .03);
        CHECK (std::abs (static_cast<double> (a.first.size()) - static_cast<double> (b.first.size())) < 100);
        // the file is as long as what it holds: no gap at its end
        const auto s = t.store.find (saved->sid);
        REQUIRE (s != nullptr);
        CHECK (s->peak <= 1.0f);
        CHECK (js::get (js::get (n, "smp"), "sid").toString() != (juce::String (c.what) == "nothing" ? juce::String() : sid));
    }
}

namespace
{
// the pitch of a tone: its rising zero crossings per second between two times
double pitchOf (const std::vector<float>& x, double from, double to, double sr = 48000)
{
    int n = 0;
    double first = 0, last = 0;
    for (auto i = static_cast<size_t> (from * sr) + 1; i < std::min (x.size(), static_cast<size_t> (to * sr)); ++i)
        if (x[i - 1] < 0 && x[i] >= 0)
        {
            last = static_cast<double> (i);
            if (n++ == 0)
                first = last;
        }
    return n > 1 ? (n - 1) * sr / (last - first) : 0;
}
} // namespace

TEST_CASE ("a slice with a pitch of its own sounds higher and lasts as long", "[sampler][slicepitch]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (96000, 440, 48000) }, 48000, "Tone");
    auto ch = model::mkSampler (sid, "Tone");
    auto smp = js::get (ch, "smp");
    auto sl = js::get (smp, "sl");
    js::set (sl, "on", true);
    js::set (sl, "pts", juce::Array<juce::var> { .25, .5, .75 }); // half a second each
    sampler::setSlicePitch (smp, 1, 7);
    sampler::setSlicePitch (smp, 2, -5);
    const auto play = [&] (int slice, sampler::NoteInfo* info = nullptr)
    {
        sampler::smpPlay (ch, 120, t.store); // asks for the stretches
        sampler::StretchCache::shared().waitForAll();
        return sampler::renderNote (ch, 60.0 + slice, .2, .85, 48000, 120, {}, t.store, info).first;
    };
    for (auto [slice, semis] : { std::pair { 0, 0.0 }, { 1, 7.0 }, { 2, -5.0 }, { 3, 0.0 } })
    {
        INFO ("slice " << slice);
        sampler::NoteInfo info;
        const auto y = play (slice, &info);
        CHECK (pitchOf (y, .1, .4) == Catch::Approx (440 * std::pow (2.0, semis / 12)).epsilon (.01));
        CHECK (level (y, .05, .45) > .1);
        CHECK (lastSound (y) / 48000.0 == Catch::Approx (.505).margin (.02)); // in time
        // the playhead goes over that slice
        CHECK (info.positionAt (.001) == Catch::Approx (slice * .25).margin (.01));
        CHECK (info.positionAt (.4) == Catch::Approx (slice * .25 + .2).margin (.01));
    }
    // like a record: higher is shorter
    js::set (sl, "keep", false);
    CHECK (lastSound (play (1)) / 48000.0 == Catch::Approx (.005 + .5 / std::pow (2.0, 7 / 12.0)).margin (.02));
    js::set (sl, "keep", true);
    // Play goes through them all, each at its pitch
    sampler::NoteOptions o;
    o.whole = true;
    sampler::NoteInfo info;
    const auto all = sampler::renderNote (ch, std::nullopt, .3, .85, 48000, 120, o, t.store, &info).first;
    CHECK (pitchOf (all, .1, .4) == Catch::Approx (440).epsilon (.01));
    CHECK (pitchOf (all, .6, .9) == Catch::Approx (440 * std::pow (2.0, 7 / 12.0)).epsilon (.01));
    CHECK (pitchOf (all, 1.1, 1.4) == Catch::Approx (440 * std::pow (2.0, -5 / 12.0)).epsilon (.01));
    CHECK (pitchOf (all, 1.6, 1.9) == Catch::Approx (440).epsilon (.01));
    CHECK (info.positionAt (1.25) == Catch::Approx (.625).margin (.01));
    // with the channel tuned as well, both count
    js::set (ch, "tune", 12);
    CHECK (pitchOf (play (1), .05, .2) == Catch::Approx (880 * std::pow (2.0, 7 / 12.0)).epsilon (.01));
    js::set (ch, "tune", 0);
    // a slice saved as a sound of its own has its pitch in it
    const auto saved = sampler::renderEdit (ch, 120, 1, t.store);
    REQUIRE (! saved.channels.empty());
    CHECK (pitchOf (saved.channels[0], .1, .4) == Catch::Approx (440 * std::pow (2.0, 7 / 12.0)).epsilon (.01));
}

TEST_CASE ("slice pitches stay with their slices", "[sampler][slicepitch]")
{
    TempStore t;
    const auto sid = t.store.store ({ tone (48000, 441, 48000) }, 48000, "Tone");
    auto ch = model::mkSampler (sid, "Tone");
    auto smp = js::get (ch, "smp");
    auto sl = js::get (smp, "sl");
    js::set (sl, "on", true);
    js::set (sl, "n", 4);
    sampler::autoSlice (smp, 120, t.store);
    sampler::setSlicePitch (smp, 1, 3);
    sampler::setSlicePitch (smp, 3, -2);
    // twice as many slices: both halves of a pitched one have its pitch
    js::set (sl, "n", 8);
    sampler::autoSlice (smp, 120, t.store);
    juce::StringArray p;
    for (int i = 0; i < 8; ++i)
        p.add (juce::String (sampler::slicePitch (smp, i), 0));
    CHECK (p.joinIntoString (" ") == "0 0 3 3 0 0 -2 -2");
    // the start moved past the first two slices: the others keep theirs
    js::set (smp, "s", .26);
    auto filled = model::smpFill (smp);
    CHECK (sampler::slicePitch (filled, 0) == 3);
    CHECK (sampler::slicePitch (filled, 1) == 3);
    CHECK (sampler::slicePitch (filled, 2) == 0);
    CHECK (sampler::slicePitch (filled, 4) == -2);
    // older projects have none, and all zeros are kept as none
    CHECK (js::get (js::get (model::smpFill (js::object()), "sl"), "pitch").size() == 0);
    for (int i = 0; i < 8; ++i)
        sampler::setSlicePitch (smp, i, 0);
    CHECK (js::get (js::get (model::smpFill (smp), "sl"), "pitch").size() == 0);
}
