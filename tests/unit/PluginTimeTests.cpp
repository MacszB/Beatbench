#include "engine/LivePlayer.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

namespace
{
// an effect that writes down what it is told of the time
struct Listener final : juce::AudioPluginInstance
{
    explicit Listener (int latency) { setLatencySamples (latency); }
    const juce::String getName() const override { return "Listener"; }
    void fillInPluginDescription (juce::PluginDescription&) const override {}
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        if (auto* h = getPlayHead())
            if (const auto p = h->getPosition())
            {
                const juce::ScopedLock l (lock);
                heard.push_back (*p);
            }
        juce::ignoreUnused (b);
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
    std::vector<juce::AudioPlayHead::PositionInfo> all() { const juce::ScopedLock l (lock); return heard; }
    juce::CriticalSection lock;
    std::vector<juce::AudioPlayHead::PositionInfo> heard;
};
double beat (const juce::AudioPlayHead::PositionInfo& p) { return *p.getPpqPosition(); }
} // namespace

TEST_CASE ("Plug-ins are told the song's tempo and place: an export", "[pluginfx]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    auto S = model::demo();
    js::set (S, "bpm", 140.0);
    const auto strip = js::get (js::get (S, "channels")[0], "id").toString();
    auto* a = new Listener (480);
    auto* b = new Listener (0);
    auto* m = new Listener (0);
    auto chains = std::make_shared<engine::FxChains>();
    for (auto* p : { a, b })
        (*chains)[strip].slots.push_back (std::make_shared<engine::PluginFx> (std::unique_ptr<juce::AudioPluginInstance> (p)));
    (*chains)["master"].slots.push_back (std::make_shared<engine::PluginFx> (std::unique_ptr<juce::AudioPluginInstance> (m)));
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.repeats = 2;
    o.tail = false;
    o.sampleRate = 48000;
    o.fx = chains;
    engine::renderSong (S, o);
    const auto x = a->all(), y = b->all(), z = m->all();
    REQUIRE (x.size() > 1000);
    CHECK_FALSE (x[0].getIsPlaying()); // (the file begins 20 ms before the first step)
    const double perBlock = 128 / 48000.0 * 140 / 60, length = js::toNumber (model::curPat (S), "len") / 4;
    double furthest = 0;
    int back = 0;
    for (size_t i = 1; i < x.size(); ++i)
    {
        CHECK (*x[i].getBpm() == 140.0);
        if (! x[i - 1].getIsPlaying())
            continue;
        const double moved = beat (x[i]) - beat (x[i - 1]);
        if (moved < 0)
        {
            ++back;
            CHECK (std::abs (moved + length - perBlock) < 1e-6); // round again, without a slip
        }
        else
            CHECK (std::abs (moved - perBlock) < 1e-6);
        furthest = std::max (furthest, beat (x[i]));
        CHECK (*x[i].getPpqPositionOfLastBarStart() == std::floor (beat (x[i]) / 4) * 4);
    }
    CHECK (back >= 1);
    CHECK (furthest < length);
    // the sound reaches the second one and the master 10 ms late: so is their time
    CHECK (std::abs (beat (x[500]) - beat (y[500]) - .01 * 140 / 60) < 1e-6);
    CHECK (std::abs (beat (x[500]) - beat (z[500]) - .01 * 140 / 60) < 1e-6);
}

TEST_CASE ("Plug-ins are told the song's tempo and place: playing, a new tempo, stop", "[pluginfx]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    auto S = model::demo();
    js::set (S, "bpm", 100.0);
    js::set (S, "mode", "pattern");
    auto* a = new Listener (0);
    auto chains = std::make_shared<engine::FxChains>();
    (*chains)[js::get (js::get (S, "channels")[0], "id").toString()].slots.push_back (std::make_shared<engine::PluginFx> (std::unique_ptr<juce::AudioPluginInstance> (a)));
    engine::LivePlayer live;
    live.prepare (48000);
    live.setProject (S);
    live.setFx (chains);
    std::vector<float> l (480), r (480);
    float* out[] = { l.data(), r.data() };
    const auto run = [&] (int blocks) { for (int i = 0; i < blocks; ++i) { live.read (out, 2, 480); live.wake(); juce::Thread::sleep (2); } };
    live.play();
    run (60);
    const auto first = a->all();
    REQUIRE (first.size() > 100);
    CHECK (first.back().getIsPlaying());
    CHECK (*first.back().getBpm() == 100.0);
    CHECK (beat (first.back()) > .3);
    auto T = js::deepCopy (S);
    js::set (T, "bpm", 160.0);
    live.setProject (T);
    run (60);
    CHECK (*a->all().back().getBpm() == 160.0);
    live.stop();
    run (30);
    CHECK_FALSE (a->all().back().getIsPlaying());
    live.release();
}
