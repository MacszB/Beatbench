#include "engine/Scheduler.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

using namespace bb;

namespace
{
struct Clicks final : engine::ScheduleTarget
{
    std::vector<std::pair<double, bool>> got;
    void trigger (const engine::NoteTrigger&) override {}
    void setParam (const juce::String&, Param, double, double, double) override {}
    void setDrive (const juce::String&, double) override {}
    void duck (const juce::String&, double, double, double) override {}
    void click (double t, bool accent) override { got.push_back ({ t, accent }); }
};
float peakOf (const std::vector<float>& x)
{
    float p = 0;
    for (auto v : x)
        p = std::max (p, std::abs (v));
    return p;
}
} // namespace

TEST_CASE ("Metronome: a click on every beat, the first of a bar accented (audio.js tick)", "[metronome]")
{
    auto S = model::demo();
    js::set (S, "mode", "pattern");
    js::set (S, "bpm", 120);
    engine::Scheduler sch;
    sch.setProject (S);
    engine::Transport tr;
    Clicks c;
    tr.start (sch, 0);
    tr.tick (sch, 0, 2.0, c); // two seconds at 120 BPM: steps of .125 s
    CHECK (c.got.empty());    // off by default
    tr.metronome = true;
    tr.tick (sch, 2.0, 2.0, c);
    REQUIRE (c.got.size() == 4); // a beat every .5 s
    CHECK (std::abs (c.got[1].first - c.got[0].first - .5) < 1e-9);
    int accents = 0;
    for (auto& [t, a] : c.got)
        accents += a ? 1 : 0;
    CHECK (accents == 1);
    tr.metroAccent = false;
    c.got.clear();
    tr.tick (sch, 4.0, 2.0, c);
    CHECK (std::none_of (c.got.begin(), c.got.end(), [] (auto& p) { return p.second; }));
}

TEST_CASE ("Metronome: the click, woodblock and beep sounds", "[metronome]")
{
    for (int kind : { 0, 1, 2 })
    {
        const auto a = engine::metronomeClick (48000, kind, true, .7f), b = engine::metronomeClick (48000, kind, false, .7f);
        CHECK (a.size() == 3360); // 70 ms
        CHECK (peakOf (a) > peakOf (b));
        CHECK (peakOf (a) < 1.0f);
        CHECK (std::abs (a.back()) < .01f); // it has died away
        CHECK (peakOf (engine::metronomeClick (48000, kind, true, 0)) == 0);
    }
    // the click's peak is .3 at the default volume (sine)
    CHECK (std::abs (peakOf (engine::metronomeClick (48000, 0, true, .7f)) - .3f) < .02f);
}
