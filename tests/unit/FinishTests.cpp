#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "dsp/Loudness.h"
#include "dsp/MasterStage.h"
#include "engine/SongRender.h"
#include "mix/Finish.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <iostream>
#include <thread>

using namespace bb;
using Catch::Approx;

namespace
{
std::vector<float> sine (double f, double amp, double secs, double sr, double phase = 0)
{
    std::vector<float> x (static_cast<size_t> (secs * sr));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float> (amp * std::sin (2 * 3.14159265358979 * f * static_cast<double> (i) / sr + phase));
    return x;
}
juce::var beat (const char* ask, unsigned seed)
{
    juce::Random rnd (static_cast<int> (seed));
    model::ProjectState st;
    st.setProject (model::demo());
    assistant::forgetTalk();
    assistant::Hooks none;
    for (auto* q : { ask, "add a bass line", "add chords", "write a melody on the lead" })
    {
        const auto r = assistant::local (q, st.project(), rnd);
        // (everything in the one pattern)
        juce::Array<juce::var> as;
        for (auto& a : r.actions)
            if (q == ask || js::get (a, "do").toString() != "newPattern")
                as.add (a);
        assistant::run (st, as, none);
    }
    auto S = js::deepCopy (st.project());
    js::set (S, "mode", "pattern");
    return S;
}
} // namespace

TEST_CASE ("Loudness: a known tone, silence, true peaks and the balance of bass and treble", "[mix][loudness]")
{
    for (double sr : { 44100.0, 48000.0 })
    {
        const auto x = sine (997, .1, 5, sr);
        const auto m = mix::measure (x, x, sr);
        CHECK (m.lufs == Approx (-20.0).margin (.1)); // (BS.1770: a 0 dB tone in both channels is 0 LUFS)
        CHECK (m.peakDb == Approx (-20.0).margin (.1));
        CHECK (m.side == Approx (0).margin (1e-6));
        CHECK (m.bands[5] > -.5);
    }
    const std::vector<float> quiet (48000, 0.0f);
    CHECK_FALSE (mix::measure (quiet, quiet, 48000).valid());
    // its highest points lie between the samples
    const auto t = sine (12000, .5, 1, 48000, 3.14159265358979 / 4);
    CHECK (mix::measure (t, t, 48000).peakDb == Approx (-6.02).margin (.35));
    CHECK (*std::max_element (t.begin(), t.end()) < .36f);
    // a quiet part doesn't pull the loudness of the loud one down
    auto y = sine (997, .1, 5, 48000);
    y.resize (y.size() * 2, 0.0f);
    CHECK (mix::measure (y, y, 48000).lufs == Approx (-20.0).margin (.3));
}

TEST_CASE ("The master stage: nothing changed when nothing is asked, its delay is known, and never over the ceiling", "[mix][master]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        INFO (sr);
        dsp::MasterStage st;
        st.prepare (sr);
        auto l = sine (440, .3, .5, sr), r = l;
        const auto was = l;
        for (size_t i = 0; i + 128 <= l.size(); i += 128)
            st.process (l.data() + i, r.data() + i, 128);
        const auto d = static_cast<size_t> (st.latency());
        double worst = 0;
        for (size_t i = 4000; i + 128 < l.size(); ++i)
            worst = std::max (worst, static_cast<double> (std::abs (l[i] - was[i - d])));
        CHECK (worst < .003);

        // 18 dB too loud, with hits: the true peak stays under the ceiling
        dsp::MasterStage loud;
        loud.set ({ { 2, -1, 1, 2 }, 18, -1 });
        loud.prepare (sr);
        juce::Random rnd (3);
        std::vector<float> a (static_cast<size_t> (sr * 2)), b (a.size());
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double t = static_cast<double> (i) / sr, hit = std::exp (-std::fmod (t, .25) * 30);
            a[i] = static_cast<float> (.6 * hit * std::sin (2 * 3.14159 * 60 * t) + .3 * hit * (rnd.nextFloat() - .5f) + .1 * std::sin (2 * 3.14159 * 5512 * t));
            b[i] = static_cast<float> (.6 * hit * std::sin (2 * 3.14159 * 60 * t) + .3 * hit * (rnd.nextFloat() - .5f));
        }
        for (size_t i = 0; i + 128 <= a.size(); i += 128)
            loud.process (a.data() + i, b.data() + i, 128);
        const auto m = mix::measure (a, b, sr);
        CHECK (m.peakDb < -.85);
        CHECK (m.peakDb > -2.0);
    }
}

TEST_CASE ("Finish: a beat is balanced and mastered, exports as loud as promised, and can be put back", "[mix][finish]")
{
    const auto S = beat ("make a trap beat", 5);
    mix::Goal g;
    const auto r = mix::finish (S, g);
    REQUIRE (r.problem.isEmpty());
    CHECK (r.said.size() >= 3);
    CHECK (r.after.lufs == Approx (-9).margin (1.6));
    CHECK (r.after.peakDb < -.8);
    auto T = js::deepCopy (S);
    mix::apply (T, r.changes);
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.repeats = 4;
    o.tail = false;
    const auto out = engine::renderSong (T, o);
    const auto m = mix::measure (out.left, out.right, 44100);
    CHECK (m.lufs == Approx (r.after.lufs).margin (.4));
    CHECK (m.peakDb < -.7);
    // the finish's delay is taken off the start
    const auto plain = engine::renderSong (S, o);
    const auto first = [] (const std::vector<float>& x) { const float top = *std::max_element (x.begin(), x.end()); return static_cast<int> (std::find_if (x.begin(), x.end(), [top] (float v) { return std::abs (v) > top * .1f; }) - x.begin()); };
    CHECK (std::abs (first (out.left) - first (plain.left)) < 400);
    // back as it was
    mix::apply (T, r.was);
    for (const char* k : { "master", "clip" })
        CHECK (juce::JSON::toString (js::get (T, k)) == juce::JSON::toString (js::get (S, k)));
    CHECK (juce::JSON::toString (js::get (T, "channels")) == juce::JSON::toString (js::get (S, "channels")));
    CHECK_FALSE (js::truthy (js::get (T, "finish")));
    CHECK (mix::isApplied (T, r.was));
    // it is saved with the song
    auto saved = js::deepCopy (S);
    mix::apply (saved, r.changes);
    CHECK (mix::isApplied (saved, r.changes));
    model::ProjectState st;
    st.setProject (saved);
    st.restore (st.snap());
    CHECK (js::truthy (js::get (js::get (st.project(), "finish"), "on")));
    // an empty song says so
    CHECK (mix::finish (model::blank(), g).problem.isNotEmpty());
}

TEST_CASE ("Finish: towards a song: its tone and its loudness", "[mix][finish]")
{
    const auto S = beat ("make a house beat", 8);
    mix::Goal plain, dark, bright;
    plain.balance = dark.balance = bright.balance = false;
    dark.like.emplace();
    dark.like->lufs = -13;
    dark.like->bands = { -8, 1, 0, -3, -7, -11, -15, -20, -26, -34 };
    dark.likeName = "Dark one";
    bright.like.emplace(); // (heard from the PC: its loudness isn't known)
    bright.like->bands = { -20, -9, -4, -4, -4, -5, -6, -7, -8, -12 };
    std::array<mix::Result, 3> r;
    std::vector<std::thread> ts;
    for (size_t i = 0; i < 3; ++i)
        ts.emplace_back ([&, i] { r[i] = mix::finish (S, i == 0 ? plain : i == 1 ? dark : bright); });
    for (auto& t : ts)
        t.join();
    const auto treble = [] (const mix::Sound& s) { return s.bands[8] - s.bands[2]; };
    CHECK (r[1].after.lufs == Approx (-13).margin (.6));
    CHECK (r[2].after.lufs == Approx (-9).margin (1.6));
    CHECK (treble (r[1].after) < treble (r[0].after) - 1);
    CHECK (treble (r[2].after) > treble (r[0].after) + 1);
    CHECK (r[1].said.joinIntoString (" ").contains ("Dark one"));
}

// BB_FINISH_SHOW=1: what it does to a beat of each genre, in numbers
TEST_CASE ("Finish: every genre, in numbers", "[.finishshow]")
{
    const std::vector<const char*> genres { "trap", "drill", "phonk", "boom bap", "lofi", "r&b", "house", "techno", "trance", "drum and bass", "uk garage", "jersey club", "afrobeats", "reggaeton", "synthwave", "pop", "ambient", "rock" };
    std::vector<juce::String> said (genres.size());
    std::vector<juce::var> beats;
    for (auto* g : genres)
        beats.push_back (beat ((juce::String ("make a ") + g + " beat").toRawUTF8(), 11));
    std::atomic<size_t> next { 0 };
    std::vector<std::thread> ts;
    for (int t = 0; t < 6; ++t)
        ts.emplace_back ([&]
        {
            for (size_t i = next++; i < genres.size(); i = next++)
            {
                mix::Goal goal;
                const auto r = mix::finish (beats[i], goal);
                juce::String s;
                s << "== " << genres[i] << " (heard as " << mix::genreOf (beats[i]) << ") " << r.problem << "\n";
                const auto row = [&s] (const char* n, const mix::Sound& x)
                {
                    s << n << juce::String (x.lufs, 1) << " LUFS " << juce::String (x.peakDb, 1) << " dB side " << juce::String (x.side, 2) << " |";
                    for (double b : x.bands)
                        s << " " << juce::String (b, 1);
                    s << "\n";
                };
                row ("  before ", r.before);
                row ("  after  ", r.after);
                for (auto& l : r.said)
                    s << "  - " << l << "\n";
                if (const auto* c = js::get (r.changes, "channels").getArray())
                    for (auto& x : *c)
                        s << "    " << js::get (model::chan (beats[i], js::get (x, "id")), "name").toString() << " " << juce::JSON::toString (js::get (x, "set"), true) << "\n";
                s << "    " << juce::JSON::toString (js::get (js::get (r.changes, "song"), "finish"), true) << "\n";
                said[i] = s;
            }
        });
    for (auto& t : ts)
        t.join();
    for (auto& s : said)
        std::cout << s;
}

TEST_CASE ("The assistant mixes and masters by ear", "[assistant][finish]")
{
    const auto S = model::demo();
    juce::Random rnd (1);
    assistant::forgetTalk();
    const auto ask = [&] (const char* q) -> juce::String
    {
        const auto r = assistant::local (q, S, rnd);
        for (auto& a : r.actions)
            if (js::get (a, "do").toString() == "finish")
                return juce::String (js::truthy (js::get (a, "off")) ? "off" : js::truthy (js::get (a, "open")) ? "open" : js::get (a, "loud").toString())
                     + (js::truthy (js::get (a, "balance")) ? " balance" : "") + (js::truthy (js::get (a, "master")) ? " master" : "");
        return {};
    };
    for (auto [q, want] : std::initializer_list<std::pair<const char*, const char*>> {
             { "master my song", "loud master" }, { "Can you mix and master this?", "loud balance master" }, { "mix it for me", "loud balance master" }, { "make it as loud as real songs", "loud balance master" },
             { "make my song ready for spotify", "streaming balance master" }, { "master it for the club", "very balance master" }, { "balance the levels", "loud balance" }, { "make it sound professional", "loud balance master" },
             { "polish the track", "loud balance master" }, { "turn the mastering off", "off" }, { "master it like that song", "open" },
             { "make it louder", "" }, { "how do I master a song?", "" }, { "make the kick as loud as the snare", "" }, { "turn the master up", "" }, { "mix the bass with the lead", "" }, { "make a trap beat", "" } })
    {
        INFO (q);
        CHECK (ask (q) == want);
    }
    CHECK (assistant::local ("make a boom bap beat", S, rnd).say.contains ("boom bap"));
}
