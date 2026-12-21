#include "dsp/PitchTrack.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "plugins/PluginScan.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>

namespace js = bb::js;

namespace
{
double medianNote (const std::vector<float>& x, double sr, double from, double to)
{
    std::vector<float> part (x.begin() + static_cast<std::ptrdiff_t> (from * sr), x.begin() + static_cast<std::ptrdiff_t> (to * sr));
    const auto pt = bb::dsp::analyzePitch (part, sr);
    std::vector<double> m;
    for (auto f : pt.f0)
        if (f > 0)
            m.push_back (bb::dsp::hzToMidi (f));
    if (m.empty())
        return 0;
    std::nth_element (m.begin(), m.begin() + static_cast<std::ptrdiff_t> (m.size() / 2), m.end());
    return m[m.size() / 2];
}
} // namespace

TEST_CASE ("VST3: an instrument channel plays its notes through the plug-in", "[plugins]")
{
    juce::ScopedJuceInitialiser_GUI gui; // plug-ins expect a message thread: this one
    const auto file = juce::File (BB_TEST_PLUGINS_DIR).getChildFile ("bb-test-synth_artefacts/Release/VST3/BB Test Synth.vst3");
    const auto scan = bb::plugins::scanInHelper (juce::File (BB_PLUGIN_SCAN_EXE), file.getFullPathName());
    REQUIRE (scan.found.size() == 1);
    const double sr = 48000;
    juce::VST3PluginFormat fmt;
    juce::String err;
    auto inst = fmt.createInstanceFromDescription (scan.found[0], sr, 128, err);
    REQUIRE (inst != nullptr);
    inst->enableAllBuses();
    inst->prepareToPlay (sr, 128);
    auto pv = std::make_shared<bb::engine::PluginVoice> (std::move (inst));

    // a project whose first channel is the plug-in (as the app makes it)
    auto S = bb::model::demo();
    auto ch = bb::model::mkSampler ({}, "Synth");
    ch.getDynamicObject()->removeProperty ("smp");
    js::set (ch, "type", "vst3");
    js::set (ch, "plug", js::obj ({ { "id", scan.found[0].createIdentifierString() }, { "name", "BB Test Synth" }, { "state", "" } }));
    juce::Array<juce::var> chans { ch };
    js::set (S, "channels", chans);
    const auto id = js::get (ch, "id").toString();

    bb::engine::VoiceContext cx;
    cx.sampleRate = sr;
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = bb::engine::VoiceContext::makeNoise (sr, cx.random);
    mixer.sync (S, 0, true);
    bb::engine::VoiceMixer voices (mixer, cx, bb::model::SoundCatalog::builtIn());
    voices.setProject (S);
    auto map = std::make_shared<bb::engine::PluginVoices>();
    (*map)[id] = pv;
    voices.setPlugins (map);

    // A4 for half a second, then C5 bent up 2 semitones over its length; then a live D5
    bb::engine::NoteTrigger a;
    a.channelId = id;
    a.time = .1;
    a.pitch = 69;
    a.duration = .5;
    a.velocity = .8;
    voices.trigger (a);
    auto b = a;
    b.time = .8;
    b.pitch = 72;
    b.duration = .6;
    b.bend = 2;
    voices.trigger (b);
    std::vector<float> l (static_cast<size_t> (sr * 2.4)), r (l.size());
    float* out[] = { l.data(), r.data() };
    size_t pos = 0;
    const auto renderTo = [&] (double t)
    {
        for (; pos + bb::dsp::quantum <= static_cast<size_t> (t * sr); pos += bb::dsp::quantum)
            voices.renderQuantum (out, static_cast<int> (pos), bb::dsp::quantum);
    };
    renderTo (1.6);
    voices.liveOn (ch, 74, .8, 99, mixer.time());
    renderTo (2.0);
    voices.liveOff (99, mixer.time());
    renderTo (2.4);

    INFO ("A4 " << medianNote (l, sr, .2, .55) << ", C5 start " << medianNote (l, sr, .82, .9) << ", end " << medianNote (l, sr, 1.3, 1.38) << ", live " << medianNote (l, sr, 1.7, 1.95));
    CHECK (medianNote (l, sr, .2, .55) == Catch::Approx (69).margin (.1));
    CHECK (medianNote (l, sr, .82, .9) == Catch::Approx (72.2).margin (.3)); // the bend starts
    CHECK (medianNote (l, sr, 1.3, 1.38) == Catch::Approx (73.8).margin (.3)); // most of the way to 2 up (83-97% through the note)
    CHECK (medianNote (l, sr, 1.7, 1.95) == Catch::Approx (74).margin (.1)); // the live note
    // silent between notes and after the live one is let go
    float gap = 0, tail = 0;
    for (size_t i = static_cast<size_t> (.65 * sr); i < static_cast<size_t> (.75 * sr); ++i)
        gap = std::max (gap, std::abs (l[i]));
    for (size_t i = static_cast<size_t> (2.1 * sr); i < static_cast<size_t> (2.3 * sr); ++i)
        tail = std::max (tail, std::abs (l[i]));
    CHECK (gap < .01f);
    CHECK (tail < .05f); // (the master's reverb tail may linger a little)
}
