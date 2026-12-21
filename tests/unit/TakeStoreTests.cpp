#include "vocals/TakeStore.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

TEST_CASE ("vocal takes are kept exactly and move as the web app packs them", "[takes]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-takes-test", "");
    std::vector<float> raw (4800), pre (2400);
    for (size_t i = 0; i < raw.size(); ++i)
        raw[i] = .4f * std::sin (static_cast<float> (i) * .03f);
    for (size_t i = 0; i < pre.size(); ++i)
        pre[i] = .01f * std::sin (static_cast<float> (i) * .7f);
    {
        vocals::TakeStore s (dir);
        REQUIRE (s.put ("t1", raw, 48000, pre));
    }
    vocals::TakeStore again (dir);
    auto t = again.find ("t1");
    REQUIRE (t != nullptr);
    CHECK (t->raw == raw); // 32-bit float on disk: exact
    CHECK (t->pre == pre);
    CHECK (t->sampleRate == 48000);
    CHECK (again.find ("nope") == nullptr);
    // a bundle's takes: 16-bit, as vocals.js b64 makes them
    const auto packed = again.pack ({ "t1" });
    REQUIRE (packed.size() == 1);
    CHECK (packed[0]["raw"].toString().length() == (4800 * 2 + 2) / 3 * 4);
    const auto dir2 = dir.getSiblingFile (dir.getFileName() + "-2");
    vocals::TakeStore other (dir2);
    CHECK (other.unpack (packed) == 1);
    auto u = other.find ("t1");
    REQUIRE (u != nullptr);
    double worst = 0;
    for (size_t i = 0; i < raw.size(); ++i)
        worst = std::max (worst, static_cast<double> (std::abs (u->raw[i] - raw[i])));
    CHECK (worst < 1.0 / 16000);
    CHECK (u->pre.size() == pre.size());
    dir.deleteRecursively();
    dir2.deleteRecursively();
}

#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

TEST_CASE ("a take in the song is heard through its vocal track", "[takes]")
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-takes-song", "");
    auto& store = vocals::TakeStore::shared();
    store.setFolder (dir);
    // a 1 s tone as the take, starting at bar 2
    std::vector<float> raw (44100);
    for (size_t i = 0; i < raw.size(); ++i)
        raw[i] = .3f * std::sin (static_cast<float> (i) * 2 * 3.14159265f * 220 / 44100);
    REQUIRE (store.put ("tk1", raw, 44100));
    auto S = model::blank (16, 120);
    for (auto& c : *js::get (S, "channels").getArray())
        js::set (c, "mute", true);
    auto v = model::mkVocal ("Vox");
    js::set (v, "rev", 0); // no reverb or delay tail after the clip
    js::set (v, "dly", 0);
    js::get (S, "channels").getArray()->add (v);
    auto take = js::object();
    js::set (take, "id", "tk1");
    js::set (take, "ch", js::get (v, "id"));
    js::set (take, "name", "Take 1");
    js::set (take, "dur", 1.0);
    js::set (take, "sr", 44100);
    js::set (S, "takes", juce::Array<juce::var> { take });
    auto k = js::object();
    js::set (k, "a", "tk1");
    js::set (k, "t", 0);
    js::set (k, "s", 16);
    js::get (S, "clips").getArray()->add (k);
    js::set (S, "mode", "song");
    engine::SongRenderOptions o;
    o.sampleRate = 48000;
    o.tail = false;
    const auto r = engine::renderSong (S, o);
    const auto rms = [&r] (double a, double b)
    {
        double s = 0;
        const auto i0 = static_cast<size_t> (a * 48000), i1 = static_cast<size_t> (b * 48000);
        for (size_t i = i0; i < i1; ++i)
            s += r.left[i] * r.left[i];
        return std::sqrt (s / static_cast<double> (i1 - i0));
    };
    // bar 2 starts at 2 s (120 BPM) plus the 20 ms lead
    INFO ("before " << rms (.5, 1.9) << ", during " << rms (2.2, 2.8) << ", after " << rms (3.3, 3.9));
    CHECK (rms (.5, 1.9) < 1e-4);
    CHECK (rms (2.2, 2.8) > .02);
    CHECK (rms (3.3, 3.9) < .01);
    store.setFolder ({});
    dir.deleteRecursively();
}
