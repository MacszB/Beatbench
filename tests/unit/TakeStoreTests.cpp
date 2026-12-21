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
