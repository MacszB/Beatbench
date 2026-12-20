#include "engine/Mixer.h"
#include "engine/Scheduler.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

// Golden fixtures: the web app's own scheduler functions run on the same projects
// (tools/make-scheduler-fixtures.mjs).
namespace
{
using bb::engine::ScheduleTarget;

juce::var fixture()
{
    juce::var v;
    const auto text = juce::File (BB_FIXTURES_DIR).getChildFile ("scheduler/scenarios.json").loadFileAsString();
    REQUIRE (bb::js::parseJson (text, v).wasOk());
    return v;
}

juce::var num (std::optional<double> v) { return v ? juce::var (*v) : juce::var(); }

// Records calls in the fixture's format.
struct Recorder final : ScheduleTarget
{
    juce::Array<juce::var> log;
    static const char* name (Param p)
    {
        switch (p)
        {
            case Param::out: return "out";
            case Param::pan: return "pan";
            case Param::rs: return "rs";
            case Param::ds: return "ds";
            case Param::lo: return "lo";
            case Param::mid: return "mid";
            case Param::hi: return "hi";
            case Param::hz: return "hz";
            case Param::master: return "master";
        }
        return "";
    }
    void trigger (const bb::engine::NoteTrigger& n) override
    {
        log.add (juce::Array<juce::var> { "trig", n.channelId, n.time, num (n.pitch), n.duration, n.velocity, n.bend, n.step, num (n.tone) });
    }
    void setParam (const juce::String& id, Param p, double v, double t, double tc) override
    {
        log.add (juce::Array<juce::var> { "param", id, name (p), v, t, tc });
    }
    void setDrive (const juce::String& id, double d) override { log.add (juce::Array<juce::var> { "drive", id, d }); }
    void duck (const juce::String& id, double t, double amt, double rel) override
    {
        log.add (juce::Array<juce::var> { "duck", id, t, amt, rel });
    }
    void audioClip (const juce::var& k, double pos, double nextT, double sd) override
    {
        log.add (juce::Array<juce::var> { "audioClip", bb::js::get (k, "a"), pos, nextT, sd });
    }
};

bool same (const juce::var& a, const juce::var& b)
{
    if (a.isDouble() || b.isDouble() || a.isInt() || b.isInt())
    {
        if (bb::js::isNullish (a) || bb::js::isNullish (b))
            return false;
        const double x = a, y = b;
        return std::abs (x - y) <= 1e-9 * std::max (1.0, std::abs (y));
    }
    return bb::js::deepEqual (a, b);
}
} // namespace

TEST_CASE ("Scheduler: the web app's schedules, event for event", "[engine][scheduler]")
{
    const auto scenarios = fixture();
    REQUIRE (scenarios.size() >= 6);
    for (auto& sc : *scenarios.getArray())
    {
        const auto name = bb::js::get (sc, "name").toString();
        INFO (name);
        bb::engine::Scheduler scheduler;
        scheduler.setProject (bb::js::get (sc, "project"));
        Recorder rec;
        scheduler.scheduleRender (bb::js::get (sc, "what").toString(), static_cast<int> (bb::js::get (sc, "repeats")), rec);

        const auto expected = bb::js::get (sc, "log");
        REQUIRE (rec.log.size() == expected.size());
        for (int i = 0; i < expected.size(); ++i)
        {
            const auto& e = expected[i];
            const auto& g = rec.log.getReference (i);
            INFO ("event " << i << ": expected " << bb::js::toJson (e) << " got " << bb::js::toJson (g));
            REQUIRE (g.size() == e.size());
            for (int f = 0; f < e.size(); ++f)
                REQUIRE (same (g[f], e[f]));
        }
    }
}

TEST_CASE ("Scheduler: hash matches the JavaScript one", "[engine][scheduler]")
{
    // values from node
    using S = bb::engine::Scheduler;
    CHECK (S::hash (1, 1) == Catch::Approx (0.08));
    CHECK (S::hash (3, 9) == Catch::Approx (0.988));
    CHECK (S::hash (12, 40) == Catch::Approx (0.173));
    CHECK (S::hash (7, 250) == Catch::Approx (0.485));
    CHECK (S::hash (90, 3) == Catch::Approx (0.547));
}

TEST_CASE ("Transport: loops the pattern and the song's loop range", "[engine][scheduler]")
{
    struct Count final : ScheduleTarget
    {
        int notes = 0;
        void trigger (const bb::engine::NoteTrigger&) override { ++notes; }
        void setParam (const juce::String&, Param, double, double, double) override {}
        void setDrive (const juce::String&, double) override {}
        void duck (const juce::String&, double, double, double) override {}
    } count;

    auto project = bb::model::demo();
    bb::js::set (project, "mode", "pattern"); // the Beat pattern: 16 steps
    bb::engine::Scheduler scheduler;
    scheduler.setProject (project);
    bb::engine::Transport transport;
    transport.start (scheduler, 0);
    const double sd = bb::model::stepSec (project);
    transport.tick (scheduler, 0, .05 + 20 * sd - 1e-9, count); // 20 steps: one pattern and 4 more
    CHECK (transport.position() == 4);
    CHECK (count.notes == 11 + 2); // the Beat has 11 hits; steps 0-3 again add the kick and a hat

    // song mode with a loop from bar 2 to bar 3: starts at the loop and wraps inside it
    bb::js::set (project, "mode", "song");
    juce::var loop;
    REQUIRE (bb::js::parseJson ("{\"a\":16,\"b\":32}", loop).wasOk());
    bb::js::set (project, "loop", loop);
    scheduler.setProject (project);
    transport.start (scheduler, 10);
    CHECK (transport.position() == 16);
    transport.tick (scheduler, 10, .05 + 20 * sd - 1e-9, count);
    CHECK (transport.position() == 20);
}
