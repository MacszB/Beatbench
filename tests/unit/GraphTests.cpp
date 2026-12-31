#include "engine/SongRender.h"
#include "graph/Voices.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SampleStore.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb::graph;

namespace
{
juce::String u (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
double at (const char* text, double x)
{
    CAPTURE (text, x);
    const Formula f (u (text), 0);
    INFO (f.problem());
    REQUIRE (f.problem().isEmpty());
    Formula::Inputs in;
    in.x = &x;
    in.sliders = { 2, 3, 4, 5 };
    double out = 0;
    f.run (in, 1, &out);
    return out;
}
juce::String wrong (const char* text, int line = 0) { return Formula (u (text), line).problem(); }
double strength (const std::vector<float>& x, double hz, double from, double to, double sr = 44100)
{
    double a = 0, b = 0;
    const auto s = static_cast<size_t> (from * sr), e = std::min (x.size(), static_cast<size_t> (to * sr));
    for (size_t i = s; i < e; ++i)
    {
        a += x[i] * std::cos (6.283185307179586 * hz * static_cast<double> (i) / sr);
        b += x[i] * std::sin (6.283185307179586 * hz * static_cast<double> (i) / sr);
    }
    return std::sqrt (a * a + b * b) / static_cast<double> (e - s) * 2;
}
Sheet one (const char* y, const char* loud = "", Sound s = Sound::sine)
{
    Sheet sheet;
    sheet.bars = 1;
    sheet.lines.push_back ({ "Test", u (y), u (loud), s, 1, 0, false, true });
    return sheet;
}
} // namespace

TEST_CASE ("Graph: equations as people write them", "[graph]")
{
    using Catch::Approx;
    const double pi = 3.141592653589793;
    CHECK (at ("1 + 2 * 3", 0) == 7);
    CHECK (at ("-x^2", 3) == -9);
    CHECK (at ("2^3^2", 0) == 512);
    CHECK (at ("2^-1", 0) == .5);
    CHECK (at ("2x + 1", 3) == 7);
    CHECK (at ("3(x+1)(x-1)", 2) == 9);
    CHECK (at ("4pix", 1) == Approx (4 * pi));
    CHECK (at ("4πx", 1) == Approx (4 * pi));
    CHECK (at ("sin(pi x / 2)", 1) == Approx (1));
    CHECK (at ("sin pi x", .5) == Approx (1));
    CHECK (at ("2 sin 2x cos x", .3) == Approx (2 * std::sin (.6) * std::cos (.3)));
    CHECK (at ("sin^2(x) + cos^2 x", .7) == Approx (1));
    CHECK (at ("x² + x³", 2) == 12);
    CHECK (at ("√(x) · 3", 4) == 6);
    CHECK (at ("|x - 5| 2", 2) == 6);
    CHECK (at ("||x| - 5|", -2) == 3);
    CHECK (at ("⌊2x⌋", 1.7) == 3);
    CHECK (at ("floor(4 * x)", .25) == 1);
    CHECK (at ("{x}", 2.25) == .25);
    CHECK (at ("4{2x}", 1.25) == 2);
    CHECK (at ("1.4 sin 40πx{x} (1 - e^(-4{x}))", 1.3) == Approx (1.4 * std::sin (40 * pi * 1.3 * .3) * (1 - std::exp (-1.2))));
    CHECK (at ("mod(x, 2)", 5.5) == 1.5);
    CHECK (at ("mod(-1, 4)", 0) == 3);
    CHECK (at ("x mod 4", 6) == 2);
    CHECK (at ("7 % 4", 0) == 3);
    CHECK (at ("a + b c - d", 0) == 9);
    CHECK (at ("ax", 4) == 8);
    CHECK (at ("exp(0) + e", 0) == Approx (1 + 2.718281828));
    CHECK (at ("y = x + 1", 1) == 2);
    CHECK (at ("f(x) = 2x", 1) == 2);
    CHECK (at ("Y1 = SIN(X)", 0) == 0);
    CHECK (at ("min(3, x, 2) + max(1, x)", 5) == 7);
    CHECK (at ("clamp(x, 0, 1)", 5) == 1);
    CHECK (at ("pick(x, 5, 6, 7)", 4) == 6);
    CHECK (at ("tri(x)", .25) == Approx (1));
    CHECK (at ("t", 2) == Approx (1)); // (half a second a beat)
    CHECK (at ("bpm", 0) == Approx (120));
    CHECK (at ("rand(3.2)", 0) == at ("rand(3.9)", 0));
    CHECK (at ("rand(3)", 0) != at ("rand(4)", 0));
    CHECK (std::abs (at ("noise(x)", 7.31)) <= 1);

    // rules: only there, or one or the other
    CHECK (at ("5 {x < 2}", 1) == 5);
    CHECK (std::isnan (at ("5 {x < 2}", 2)));
    CHECK (at ("5 + x {0 < x < 2}", 1) == 6);
    CHECK (std::isnan (at ("5 + x {0 < x < 2}", 0)));
    CHECK (std::isnan (at ("5 {{x} >= .5}", 1.25)));
    CHECK (at ("5 {{x} ≥ .5}", 1.75) == 5);
    CHECK (std::isnan (at ("1 {x > 1, x < 3}", 4)));
    CHECK (at ("{x < 2: 7, x < 4: 8, 9}", 1) == 7);
    CHECK (at ("{x < 2: 7, x < 4: 8, 9}", 3) == 8);
    CHECK (at ("{x < 2: 7, x < 4: 8, 9}", 5) == 9);
    CHECK (std::isnan (at ("{x < 2: 7}", 3)));
    CHECK (at ("if(x = 2, 1, 0)", 2) == 1);
    CHECK (at ("1 {x in {4, 5, 12}}", 5) == 1);
    CHECK (std::isnan (at ("1 {x ∈ {4, 5, 12}}", 6)));
    CHECK (at ("3 {hit(x, 0, 6)}", 6.5) == 3);
    CHECK (std::isnan (at ("3 {hit(x, 0, 6)}", 5)));
    CHECK (at ("1 {x < 1 or x > 3}", 4) == 1);
    int hits = 0;
    juce::String shape;
    for (int i = 0; i < 16; ++i)
    {
        const bool h = ! std::isnan (at ("1 {euclid(5, 16, x)}", i));
        hits += h ? 1 : 0;
        shape << (h ? "x" : ".");
    }
    CHECK (hits == 5);
    CHECK (shape[0] == 'x');
    CHECK (std::isnan (at ("sqrt(x)", -1)));

    // what is wrong, in plain words, and nothing breaks
    CHECK (wrong ("sin(x").contains ("missing"));
    CHECK (wrong ("sin(x))").contains ("too many"));
    CHECK (wrong ("2 +").contains ("missing"));
    CHECK (wrong ("foo(x)").contains ("foo"));
    CHECK (wrong ("0,5").contains ("0.5"));
    CHECK (wrong ("1.2.3").contains ("two points"));
    CHECK (wrong ("mod(3)").contains ("2 values"));
    CHECK (wrong ("y1 + 1").contains ("first line"));
    CHECK (wrong ("y3 + 1", 2).contains ("y1 to y2"));
    CHECK (wrong ("y2 + 1", 2).isEmpty());
    CHECK (wrong ("y").isNotEmpty());
    CHECK (wrong ("sin").isNotEmpty());
    CHECK (wrong ("{x").isNotEmpty());
    CHECK (wrong ("|x").isNotEmpty());
    CHECK (wrong ("").isEmpty());
    CHECK (Formula ("  ", 0).empty());
    CHECK (wrong (juce::String::repeatedString ("(", 500).toRawUTF8()).isNotEmpty());
    CHECK (wrong (juce::String::repeatedString ("-", 1900).toRawUTF8()).isNotEmpty());
    juce::Random dice (7);
    const juce::String bits ("x+-*/^(){}|<>=,.:12absincosy mod floor pick in");
    for (int k = 0; k < 20000; ++k)
    {
        juce::String s;
        for (int i = dice.nextInt (24); i > 0; --i)
            s << juce::String::charToString (bits[dice.nextInt (bits.length())]);
        const Formula f (s, 1);
        const double x = 1.5;
        double out = 0;
        Formula::Inputs in;
        in.x = &x;
        f.run (in, 1, &out);
    }
    for (auto& h : Formula::help())
        if (const juce::String w (h.write); ! w.contains (" or ") && ! w.contains ("...") && ! w.startsWith ("a, b"))
        {
            CAPTURE (h.write);
            CHECK (Formula (w, 3).problem().isEmpty());
        }
}

TEST_CASE ("Graph: a curve is a sound", "[graph]")
{
    Tune song; // 120 BPM, A minor: height 0 is 110 Hz
    const auto a = Score (one ("0"), song).render (0, 44100);
    CHECK (a.size() == 88200);
    CHECK (strength (a, 110, .1, 1.9) == Catch::Approx (.85).margin (.02));
    const auto up = Score (one ("12"), song).render (0, 44100);
    CHECK (strength (up, 220, .1, 1.9) > .8);
    song.key = 0; // C: height 0 is C3
    CHECK (strength (Score (one ("0"), song).render (0, 44100), 130.813, .1, 1.9) > .8);
    song.key = 9;

    // a gap is silence, and nothing clicks at its edges
    const auto gaps = Score (one ("0 {{x} < .5}"), song).render (0, 44100);
    float quiet = 0, jump = 0;
    for (size_t i = 0; i < gaps.size(); ++i)
    {
        const double beat = static_cast<double> (i) / 22050, in = beat - std::floor (beat);
        if (in > .53 && in < .99)
            quiet = std::max (quiet, std::abs (gaps[i]));
        if (i > 0)
            jump = std::max (jump, std::abs (gaps[i] - gaps[i - 1]));
    }
    CHECK (quiet == 0);
    CHECK (jump < .03f);

    // the pitch follows the curve; in key it steps from note to note
    const auto rise = Score (one ("12 floor(x)"), song).render (0, 44100);
    CHECK (strength (rise, 110, .05, .45) > .7);
    CHECK (strength (rise, 440, 1.05, 1.45) > .7);
    auto keyed = one ("4.2");
    keyed.lines[0].inKey = true;
    CHECK (strength (Score (keyed, song).render (0, 44100), 146.832, .1, 1.9) > .8); // (5: D, not C#)

    // loudness
    CHECK_FALSE (Score (one ("0", "x/4"), song).silentPart (0));
    CHECK (Score (one ("0", "(x - 2)/2"), song).silentPart (0) == std::pair { 0.0, 2.0 });
    CHECK_FALSE (Score (one ("0 {x >= 2}", "(x - 2)/2"), song).silentPart (0));
    const auto half = Score (one ("0", "x/4"), song).render (0, 44100);
    CHECK (strength (half, 110, .95, 1.05) == Catch::Approx (.425).margin (.05));
    // raw waves
    const auto raw = Score (one ("sin(tau 200 t)", "", Sound::wave), song).render (0, 44100);
    CHECK (strength (raw, 200, .1, 1.9) > .7);
    CHECK (strength (Score (one ("1", "", Sound::wave), song).render (0, 44100), 110, .2, 1.9) < .01);
    // the sliders
    auto s = one ("a");
    s.sliders[0] = 12;
    CHECK (strength (Score (s, song).render (0, 44100), 220, .1, 1.9) > .8);
    CHECK (Score (s, song).usesSlider (0));
    CHECK_FALSE (Score (s, song).usesSlider (1));

    // a line that builds on another one, that can't be read, that is empty, and giving up
    s = one ("5");
    s.lines.push_back ({ "Up", "y1 + 7", "", Sound::sine, 1, 0, false, true });
    CHECK (strength (Score (s, song).render (1, 44100), 220, .1, 1.9) > .8);
    const auto before = Score (s, song).signature (1);
    s.lines[0].y = "6";
    CHECK (Score (s, song).signature (1) != before);
    s.lines[0].volume = .1;
    const auto same = Score (s, song).signature (1);
    s.lines[0].grit = .5; // (only its curve is used)
    CHECK (Score (s, song).signature (1) == same);
    s.lines[0].y = "6 +";
    CHECK (Score (s, song).problem (0).isNotEmpty());
    CHECK (Score (s, song).problem (1).contains ("y1"));
    CHECK (strength (Score (s, song).render (1, 44100), 220, .1, 1.9) == 0);
    CHECK (Score (one (""), song).render (0, 44100).size() == 88200);
    CHECK (Score (one ("0"), song).render (0, 44100, [] { return true; }).empty());
}

TEST_CASE ("Graph: a curve is notes", "[graph]")
{
    const Tune song;
    const auto n = Score (one ("pick(x, 0, 0, 3, 7)", "1 - .5{x}"), song).notes (0);
    REQUIRE (n.size() == 4); // (the two that are the same are struck twice)
    CHECK (n[0].pitch == 45);
    CHECK (n[1].pitch == 45);
    CHECK (n[1].start == 4);
    CHECK (n[2].pitch == 48);
    CHECK (n[3].pitch == 52);
    CHECK (n[3].start == 12);
    CHECK (n[3].length == 4);
    const auto g = Score (one ("12 {{x} < .5}"), song).notes (0);
    REQUIRE (g.size() == 4);
    CHECK (g[2].start == 8);
    CHECK (g[2].length == 2);
    CHECK (Score (one ("0 {x < 0}"), song).notes (0).empty());
}

namespace
{
// a line played from the piano roll by its own sounds
std::vector<float> played (const std::vector<Voice>& voices, double bpm, int bars, double sr)
{
    namespace js = bb::js;
    auto S = bb::model::demo();
    js::set (S, "bpm", bpm);
    js::set (S, "swing", 0.0);
    js::set (S, "master", 1.0);
    js::set (S, "autos", juce::Array<juce::var>());
    js::set (S, "channels", juce::Array<juce::var>());
    const auto pattern = bb::model::mkPat ("Graph", bars * 16);
    for (auto& v : voices)
    {
        const auto c = bb::model::mkSampler (bb::sampler::SampleStore::shared().store ({ v.sound }, v.sampleRate, "line"), "line");
        applyTo (c, v);
        js::set (c, "vol", 1.0);
        js::get (S, "channels").getArray()->add (c);
        juce::Array<juce::var> notes;
        for (auto& n : v.notes)
            notes.add (js::obj ({ { "p", n.pitch }, { "s", n.start }, { "l", n.length }, { "v", n.velocity } }));
        js::set (bb::model::cell (pattern, js::get (c, "id").toString()), "notes", notes);
    }
    js::set (S, "patterns", juce::Array<juce::var> { pattern });
    js::set (S, "cur", js::get (pattern, "id"));
    js::set (S, "clips", juce::Array<juce::var> { js::obj ({ { "id", "k" }, { "t", 0 }, { "p", js::get (pattern, "id") }, { "s", 0.0 } }) });
    bb::engine::SongRenderOptions o;
    o.sampleRate = sr;
    o.tail = false;
    o.bypassDynamics = true;
    const auto r = bb::engine::renderSong (S, o);
    return { r.left.begin(), r.left.end() };
}
} // namespace

TEST_CASE ("Graph: a line in the piano roll sounds like the graph", "[graph]")
{
    const Tune song; // height 0 is A2, note 45
    // one steady tone for every note, with the line's fade
    auto v = voices (Score (one ("12 + pick(x, 0, 3, 7, 12)", "e^(-2{x})", Sound::saw), song), 0);
    REQUIRE (v.size() == 1);
    REQUIRE (v[0].notes.size() == 4);
    CHECK (v[0].holds);
    CHECK (v[0].notes[2].pitch == 45 + 19);
    CHECK (v[0].notes[2].start == 8);
    CHECK (v[0].notes[2].length == Catch::Approx (4).margin (.1));
    CHECK (v[0].decay == Catch::Approx (.75).epsilon (.2)); // (e^-2 a beat at 120: 3 x .25 s)
    // a kick keeps its drop, as one hit
    v = voices (Score (one ("40e^(-14{x}) - 14", "1 - {x}^2"), song), 0);
    REQUIRE (v.size() == 1);
    CHECK_FALSE (v[0].holds);
    REQUIRE (v[0].notes.size() == 4);
    CHECK (v[0].notes[0].pitch == 31);
    CHECK (v[0].notes[3].start == 12);
    // an accent is a louder note
    v = voices (Score (one ("36", "e^(-8{4x}) * pick(4x, .5, .3, 1, .3)", Sound::noise), song), 0);
    REQUIRE (v.size() == 1);
    REQUIRE (v[0].notes.size() == 16);
    CHECK (v[0].notes[2].velocity > .95);
    CHECK (v[0].notes[0].velocity == Catch::Approx (.29).margin (.05));
    // a slide that is a tune becomes its notes; a riser stays one sound
    CHECK (voices (Score (one ("12 + 7sin(pi x/2)"), song), 0)[0].notes.size() > 8);
    v = voices (Score (one ("6x + .8sin(40pi x)", "x/4", Sound::saw), song), 0);
    REQUIRE (v.size() == 1);
    CHECK (v[0].notes.size() == 1);
    CHECK (v[0].beats == Catch::Approx (4).margin (.1));
    // raw waves and a buzz too; silence and half an equation are nothing
    CHECK (voices (Score (one ("sin(tau 200 t)", "", Sound::wave), song), 0)[0].notes.size() == 1);
    CHECK (voices (Score (one ("pick(64x, 0, 12)"), song), 0)[0].notes.size() == 1);
    CHECK (voices (Score (one ("0 {x < 0}"), song), 0).empty());
    CHECK (voices (Score (one ("0", "0"), song), 0).empty());
    CHECK (voices (Score (one ("6 +"), song), 0).empty());
    CHECK (voices (Score (one (""), song), 0).empty());

    // every line of the examples: as loud at every moment as it is in the graph
    constexpr double sr = 44100;
    for (auto& e : examples())
    {
        Tune t = song;
        t.bpm = e.madeFor;
        const Score s (e, t);
        for (int i = 0; i < static_cast<int> (e.lines.size()); ++i)
        {
            const auto parts = voices (s, i);
            const auto a = s.render (i, sr), b = played (parts, t.bpm, e.bars, sr);
            REQUIRE (b.size() > a.size() / 2);
            const auto level = [&] (const std::vector<float>& x, size_t from, size_t n) { double q = 0; for (size_t k = from; k < std::min (from + n, x.size()); ++k) q += static_cast<double> (x[k]) * x[k]; return std::sqrt (q / static_cast<double> (n)); };
            const auto step = static_cast<size_t> (60 / t.bpm / 4 * sr);
            // (the song starts a moment later than the graph does)
            double best = 9, ratio = 0;
            for (size_t late = 0; late < static_cast<size_t> (.08 * sr); late += 220)
            {
                double off = 0, all = 0, other = 0;
                for (size_t k = 0; k + step <= a.size(); k += step)
                {
                    const double x = level (a, k, step), y = level (b, k + late, step);
                    off += (x - y) * (x - y);
                    all += x * x;
                    other += y * y;
                }
                if (const double d = std::sqrt (off / all); d < best)
                {
                    best = d;
                    ratio = 10 * std::log10 (other / all);
                }
            }
            size_t count = 0;
            for (auto& p : parts)
                count += p.notes.size();
            CAPTURE (e.title, e.lines[static_cast<size_t> (i)].name, parts.size(), count, best, ratio);
            if (juce::SystemStats::getEnvironmentVariable ("BB_GRAPH_SAY", {}).isNotEmpty())
                printf ("%-14s %-18s %d sound%s %3d notes, %s, apart %.2f, %+.1f dB\n", e.title.toRawUTF8(), e.lines[static_cast<size_t> (i)].name.toRawUTF8(), static_cast<int> (parts.size()), parts.size() == 1 ? " " : "s",
                        static_cast<int> (count), parts[0].holds ? "tone" : "hit ", best, ratio);
            CHECK (parts.size() <= 3);
            CHECK (best < .35);
            CHECK (std::abs (ratio) < 2);
        }
    }
}

TEST_CASE ("Graph: the examples", "[graph]")
{
    const Tune song;
    for (auto& e : examples())
    {
        CAPTURE (e.title);
        Tune t = song;
        t.bpm = e.madeFor;
        const Score s (e, t);
        std::vector<std::vector<float>> parts;
        std::vector<std::pair<const std::vector<float>*, double>> all;
        for (int i = 0; i < static_cast<int> (e.lines.size()); ++i)
        {
            CAPTURE (e.lines[static_cast<size_t> (i)].name);
            CHECK (s.problem (i).isEmpty());
            parts.push_back (s.render (i, 44100));
        }
        for (size_t i = 0; i < parts.size(); ++i)
        {
            CAPTURE (e.lines[i].name);
            all.emplace_back (&parts[i], e.lines[i].volume);
            float top = 0;
            for (const float v : parts[i])
                top = std::max (top, std::abs (v));
            CHECK (top > .15f);
            CHECK (top <= 1.0f);
        }
        for (const float v : mix (all))
            if (! (std::abs (v) <= 1.0f))
                FAIL ("too loud");
        // saved in a project and read back
        const auto back = Sheet::from (e.toVar());
        CHECK (back.toVar().getDynamicObject() != nullptr);
        CHECK (bb::js::toJson (back.toVar()) == bb::js::toJson (e.toVar()));
    }
    for (auto& l : starters())
    {
        Sheet s;
        s.lines.push_back (l);
        CAPTURE (l.name);
        CHECK (Score (s, song).problem (0).isEmpty());
    }
    // a line taken away: the ones that build on it keep their curve
    auto h = examples()[2];
    double b = 0;
    const auto fifth = [&b, &song] (const Sheet& s) { double y = 0, v = 0; Score (s, song).at (static_cast<int> (s.lines.size()) - 1, &b, 1, &y, &v); return y; };
    while (b < 8 && std::isnan (fifth (h))) // (a moment it sounds)
        b += .05;
    const double was = fifth (h);
    REQUIRE (! std::isnan (was));
    h.removeLine (0);
    CHECK (h.lines.back().y.contains ("y4"));
    CHECK (fifth (h) == was);
    h.removeLine (3);
    CHECK (fifth (h) == was);
    CHECK (Formula ("12 { {2x} < 0.5 }", 0).problem().isEmpty()); // (as the assistant is told to write it)
    CHECK (Sheet::from ({}).lines.empty());
    CHECK (Sheet::from (juce::JSON::parse (R"({"bars":99,"lines":[5,{"y":7,"vol":"x"}]})")).lines.size() == 1);
}

// BB_GRAPH_OUT=<folder>: the examples as WAV files, alone and together, to listen to
TEST_CASE ("Graph: the examples, to listen to", "[.graph]")
{
    const juce::File dir (juce::SystemStats::getEnvironmentVariable ("BB_GRAPH_OUT", {}));
    for (auto& e : examples())
    {
        Tune t;
        t.bpm = e.madeFor;
        const Score s (e, t);
        std::vector<std::vector<float>> parts (e.lines.size());
        std::vector<std::pair<const std::vector<float>*, double>> all;
        const auto from = juce::Time::getMillisecondCounterHiRes();
        for (size_t i = 0; i < parts.size(); ++i)
            parts[i] = s.render (static_cast<int> (i), 44100);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - from;
        const auto rms = [] (const std::vector<float>& x) { double q = 0; for (const float v : x) q += v * v; return 10 * std::log10 (1e-12 + q / static_cast<double> (x.size())); };
        printf ("%s: made in %.0f ms\n", e.title.toRawUTF8(), ms);
        for (size_t i = 0; i < parts.size(); ++i)
        {
            all.emplace_back (&parts[i], e.lines[i].volume);
            printf ("  %-20s %6.1f dB in the mix\n", e.lines[i].name.toRawUTF8(), rms (mix ({ all.back() })));
        }
        const auto m = mix (all);
        printf ("  together %.1f dB\n", rms (m));
        dir.getChildFile (e.title + ".f32").replaceWithData (m.data(), m.size() * sizeof (float));
    }
}
