#include "assistant/Actions.h"
#include "engine/LivePlayer.h"
#include "engine/SongRender.h"
#include "midi/MidiLearn.h"
#include "model/EffectPlaces.h"
#include "model/Lookup.h"
#include "model/PatternMix.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace bb;

namespace
{
// a lead alone, the same two notes in two patterns, one after the other in the song
struct Two
{
    juce::var S = model::demo();
    juce::String lead, one, two;
    Two()
    {
        auto channels = js::get (S, "channels");
        const auto ch = js::deepCopy (channels[channels.size() - 1]);
        lead = js::get (ch, "id").toString();
        js::set (ch, "rev", 0.0);
        js::set (ch, "dly", 0.0);
        js::set (S, "channels", juce::Array<juce::var> { ch });
        auto a = model::mkPat ("Verse"), b = model::mkPat ("Chorus");
        for (auto* p : { &a, &b })
            js::set (model::cell (*p, lead), "notes", juce::Array<juce::var> { js::obj ({ { "p", 69 }, { "s", 0.0 }, { "l", 3.0 }, { "v", .8 } }), js::obj ({ { "p", 72 }, { "s", 8.0 }, { "l", 3.0 }, { "v", .8 } }) });
        one = js::get (a, "id").toString();
        two = js::get (b, "id").toString();
        js::set (S, "patterns", juce::Array<juce::var> { a, b });
        js::set (S, "cur", two);
        js::set (S, "swing", 0.0);
        js::set (S, "autos", juce::Array<juce::var>());
        js::set (S, "clips", juce::Array<juce::var> { js::obj ({ { "id", "k1" }, { "t", 0 }, { "p", one }, { "s", 0.0 } }), js::obj ({ { "id", "k2" }, { "t", 0 }, { "p", two }, { "s", 16.0 } }) });
    }
    engine::SongRenderResult song() const
    {
        engine::SongRenderOptions o;
        o.sampleRate = 48000;
        o.tail = false;
        o.bypassDynamics = true;
        return engine::renderSong (S, o);
    }
    // the energy of each side in one of the two bars
    std::pair<double, double> bar (const engine::SongRenderResult& r, int n) const
    {
        const auto len = static_cast<size_t> (model::stepSec (S) * 16 * 48000), from = static_cast<size_t> (.02 * 48000) + len * static_cast<size_t> (n);
        double l = 0, rr = 0;
        for (size_t i = from; i < std::min (from + len * 3 / 4, r.left.size()); ++i)
        {
            l += static_cast<double> (r.left[i]) * r.left[i];
            rr += static_cast<double> (r.right[i]) * r.right[i];
        }
        return { l, rr };
    }
};
} // namespace

TEST_CASE ("A mix of its own in a pattern is heard in that pattern only", "[patternmix]")
{
    Two t;
    const auto before = t.song();
    CHECK (t.bar (before, 0).first == Catch::Approx (t.bar (before, 1).first).epsilon (.15));
    CHECK (model::stripIn (t.S, t.lead) == t.lead);

    // a copy at first: nothing sounds different
    model::setOwnMix (t.S, t.lead, t.two, true);
    const auto strip = model::stripIn (t.S, t.lead);
    CHECK (strip == t.lead + "@" + t.two);
    CHECK (model::stripName (t.S, strip).endsWith (" in Chorus"));
    const auto same = t.song();
    CHECK (t.bar (same, 1).first == Catch::Approx (t.bar (before, 1).first).epsilon (.1));
    CHECK (same.voicesPlayed == before.voicesPlayed); // (every note once)

    // to the right and quiet in the chorus: the verse stays as it was
    js::set (model::mixOf (t.S, strip), "pan", 1.0);
    const auto moved = t.song();
    CHECK (t.bar (moved, 0).first == Catch::Approx (t.bar (before, 0).first).epsilon (.02));
    CHECK (t.bar (moved, 1).first < t.bar (moved, 1).second * .01);
    CHECK (js::toNumber (model::chan (t.S, t.lead), "pan") != 1.0);

    // muting the channel mutes it everywhere; the shared mix again
    js::set (model::chan (t.S, t.lead), "mute", true);
    const auto off = t.song();
    CHECK (t.bar (off, 0).first + t.bar (off, 1).second < 1e-6);
    js::set (model::chan (t.S, t.lead), "mute", false);
    model::setOwnMix (t.S, t.lead, t.two, false);
    CHECK (model::stripIn (t.S, t.lead) == t.lead);
    CHECK (t.bar (t.song(), 1).first == Catch::Approx (t.bar (before, 1).first).epsilon (.02));
}

TEST_CASE ("A pattern's own mix: playing, its meter and spectrum, and a key played by hand", "[patternmix]")
{
    Two t;
    js::set (t.S, "mode", "pattern");
    model::setOwnMix (t.S, t.lead, t.two, true);
    const auto strip = model::stripIn (t.S, t.lead);
    js::set (model::mixOf (t.S, strip), "pan", 1.0);
    engine::LivePlayer live;
    live.prepare (48000);
    live.setProject (t.S);
    live.setTap (strip);
    std::vector<float> l (480), r (480), tap (2048);
    float* out[] = { l.data(), r.data() };
    const auto run = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { live.read (out, 2, 480); live.wake(); juce::Thread::sleep (2); } };
    const auto loudest = [&] { live.readTap (tap.data(), 2048); float m = 0; for (auto v : tap) m = std::max (m, std::abs (v)); return m; };
    live.play();
    run (25);
    const auto m = live.takeMeter (t.lead); // the channel's meter shows it
    CHECK (m.second > .01f);
    CHECK (m.first < m.second * .1f);
    CHECK (loudest() > .001f);
    live.stop();
    run (150);
    live.takeMeter (t.lead);
    engine::LivePlayer::LiveEvent e;
    t.lead.copyToUTF8 (e.channel, sizeof (e.channel));
    e.key = 5;
    live.live (e);
    run (25);
    const auto k = live.takeMeter (t.lead);
    CHECK (k.second > .01f);
    CHECK (k.first < k.second * .1f);
    live.release();
}

TEST_CASE ("A pattern's own mix: what the engine gets", "[patternmix]")
{
    Two t;
    CHECK (model::forEngine (t.S).getDynamicObject() == t.S.getDynamicObject()); // none: nothing is copied
    js::set (t.S, "autos", juce::Array<juce::var> { js::obj ({ { "id", "x" }, { "ch", t.lead }, { "k", "vol" }, { "pts", juce::Array<juce::var> { js::obj ({ { "s", 0.0 }, { "v", 0.0 } }) } } }) });
    js::set (model::ascEnsure (t.S), "src", "chans");
    js::set (js::get (t.S, "asc"), "trig", juce::Array<juce::var> { t.lead });
    model::setOwnMix (t.S, t.lead, t.two, true);
    const auto was = js::toJson (t.S);
    const auto E = model::forEngine (t.S);
    CHECK (js::toJson (t.S) == was); // the project itself stays
    CHECK (js::get (E, "channels").size() == 2);
    const auto strip = model::stripIn (t.S, t.lead);
    CHECK (js::has (js::get (model::pat (E, t.two), "data"), strip));
    CHECK_FALSE (js::has (js::get (model::pat (E, t.two), "data"), t.lead));
    CHECK (js::has (js::get (model::pat (E, t.one), "data"), t.lead));
    CHECK (js::get (E, "autos").size() == 2);
    CHECK (model::ascSources (E, model::ascOf (E)).size() == 2);
    CHECK (model::stripIn (E, t.lead) == strip); // a key played by hand goes to it too
    CHECK (model::forEngine (E).getDynamicObject() == E.getDynamicObject());
    // the volume lane is at zero: it reaches the pattern's own strip too (the first moment is the fader on its way down)
    const auto r = t.song();
    CHECK (t.bar (r, 1).first < 1e-3);
}

TEST_CASE ("A pattern's own mix: plug-in effects, MIDI knobs and the assistant", "[patternmix]")
{
    Two t;
    model::addEffectTo (t.S, t.lead, js::obj ({ { "uid", "aaaa" }, { "id", "p" }, { "name", "Stacks" }, { "state", "one" }, { "bypass", false }, { "group", "g1" }, { "linked", true } }));
    model::setOwnMix (t.S, t.lead, t.two, true);
    const auto strip = model::stripIn (t.S, t.lead);
    const auto own = model::effectList (t.S, strip);
    REQUIRE (own.size() == 1);
    CHECK (js::get (own[0], "state").toString() == "one"); // set the same to begin with
    CHECK (js::get (own[0], "uid").toString() != "aaaa");
    CHECK (model::effectPlaces (t.S, "aaaa").size() == 1); // and apart from then on
    model::addEffectTo (t.S, strip, js::obj ({ { "uid", "bbbb" }, { "id", "q" }, { "name", "Echo" } }));
    CHECK (model::effectList (t.S, t.lead).size() == 1);
    CHECK (js::get (model::effectSlot (t.S, "bbbb"), "name").toString() == "Echo");
    // a copy of the pattern: its effects get ids of their own
    auto copy = js::deepCopy (model::pat (t.S, t.two));
    js::set (copy, "id", "copy");
    js::get (t.S, "patterns").getArray()->add (copy);
    CHECK (model::ownEffectIds (t.S));
    CHECK_FALSE (model::ownEffectIds (t.S));
    CHECK (js::get (model::effectList (t.S, t.lead + "@copy")[1], "uid").toString() != "bbbb");

    // a controller's knob and the assistant turn the mix of the open pattern
    CHECK (midi::set (t.S, "ch1.vol", .25));
    CHECK (js::toNumber (model::mixOf (t.S, strip), "vol") == Catch::Approx (.25));
    CHECK (js::toNumber (model::chan (t.S, t.lead), "vol") != Catch::Approx (.25));
    CHECK (*midi::get (t.S, "ch1.vol") == Catch::Approx (.25));
    js::set (t.S, "cur", t.one);
    CHECK (midi::set (t.S, "ch1.vol", .7));
    CHECK (js::toNumber (model::chan (t.S, t.lead), "vol") == Catch::Approx (.7));
    CHECK (js::toNumber (model::mixOf (t.S, strip), "vol") == Catch::Approx (.25));
    // saved and opened again
    model::ProjectFile f;
    REQUIRE (model::readProjectText (model::projectToJson (t.S), f).wasOk());
    CHECK (js::toNumber (model::mixOf (f.project, strip), "vol") == Catch::Approx (.25));
}

TEST_CASE ("A knob sends the sound settings on without the notes", "[patternmix]")
{
    Two t;
    model::setOwnMix (t.S, t.lead, t.two, true);
    const auto before = js::deepCopy (t.S);
    js::set (model::chan (t.S, t.lead), "vol", .1);
    js::set (model::mixOf (t.S, t.lead + "@" + t.two), "vol", .2);
    js::set (t.S, "master", .3);
    const auto after = model::copyKeepingNotes (t.S, before);
    CHECK (js::deepEqual (after, t.S));
    CHECK (js::get (model::pat (after, t.one), "data").getObject() == js::get (model::pat (before, t.one), "data").getObject()); // (the same notes, not copied)
    CHECK (model::chan (after, t.lead).getObject() != model::chan (t.S, t.lead).getObject());
    // another set of patterns: all of it
    js::get (t.S, "patterns").getArray()->remove (0);
    CHECK (js::deepEqual (model::copyKeepingNotes (t.S, before), t.S));
    CHECK (js::deepEqual (model::copyKeepingNotes (t.S, {}), t.S));

    // and it is heard while playing
    Two u;
    js::set (u.S, "mode", "pattern");
    engine::LivePlayer live;
    live.prepare (48000);
    live.setProject (u.S);
    std::vector<float> l (480), r (480);
    float* out[] = { l.data(), r.data() };
    const auto loud = [&] (const juce::String& id)
    {
        for (int i = 0; i < 60; ++i) { live.read (out, 2, 480); live.wake(); juce::Thread::sleep (1); }
        live.takeMeter (id);
        for (int i = 0; i < 120; ++i) { live.read (out, 2, 480); live.wake(); juce::Thread::sleep (1); }
        const auto m = live.takeMeter (id);
        return std::max (m.first, m.second);
    };
    live.play();
    CHECK (loud (u.lead) > .01f);
    js::set (model::chan (u.S, u.lead), "vol", 0.0);
    live.setProject (u.S, true);
    CHECK (loud (u.lead) < .001f);
    js::set (model::chan (u.S, u.lead), "vol", .8);
    live.setProject (u.S, true);
    CHECK (loud (u.lead) > .01f);
    js::set (u.S, "master", 0.0);
    live.setProject (u.S, true);
    CHECK (loud ("master") < .001f);
}

TEST_CASE ("A volume that can't be heard says why", "[patternmix]")
{
    Two t;
    auto c = model::chan (t.S, t.lead);
    js::set (t.S, "mode", "song");
    CHECK (model::whySilent (t.S, t.lead).isEmpty());
    js::set (c, "mute", true);
    CHECK (model::whySilent (t.S, t.lead).contains ("muted"));
    js::set (c, "mute", false);
    const auto clips = js::get (t.S, "clips");
    for (auto& tk : *js::get (t.S, "tracks").getArray())
        js::set (tk, "mute", true);
    CHECK (model::whySilent (t.S, t.lead).contains ("muted playlist tracks"));
    js::set (t.S, "clips", juce::Array<juce::var>());
    CHECK (model::whySilent (t.S, t.lead).contains ("isn't in the playlist"));
    js::set (t.S, "mode", "pattern");
    CHECK (model::whySilent (t.S, t.lead).isEmpty());
    for (auto& p : *js::get (t.S, "patterns").getArray())
        if (js::get (p, "id").toString() == js::get (t.S, "cur").toString())
            js::remove (js::get (p, "data"), t.lead);
    CHECK (model::whySilent (t.S, t.lead).contains ("nothing in this pattern"));
    for (auto& p : *js::get (t.S, "patterns").getArray())
        js::remove (js::get (p, "data"), t.lead);
    CHECK (model::whySilent (t.S, t.lead).contains ("no notes yet"));
}
