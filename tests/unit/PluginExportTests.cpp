#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "plugins/PluginScan.h"

#include <catch2/catch_test_macros.hpp>

namespace js = bb::js;

namespace
{
std::unique_ptr<juce::AudioPluginInstance> make (const char* target, const char* name, double sr)
{
    const auto file = juce::File (BB_TEST_PLUGINS_DIR).getChildFile (juce::String (target) + "_artefacts/Release/VST3/" + name + ".vst3");
    static std::map<juce::String, juce::PluginDescription> descs;
    if (descs.count (target) == 0)
        descs[target] = bb::plugins::scanInHelper (juce::File (BB_PLUGIN_SCAN_EXE), file.getFullPathName()).found.at (0);
    juce::VST3PluginFormat fmt;
    juce::String err;
    auto inst = fmt.createInstanceFromDescription (descs[target], sr, 128, err);
    inst->enableAllBuses();
    inst->setNonRealtime (true);
    inst->prepareToPlay (sr, 128);
    return inst;
}
// the first sample louder than a threshold
int onset (const std::vector<float>& x)
{
    for (size_t i = 0; i < x.size(); ++i)
        if (std::abs (x[i]) > .01f)
            return static_cast<int> (i);
    return -1;
}
} // namespace

TEST_CASE ("VST3: export renders the plug-ins, on time", "[plugins]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 48000;
    // a kick on step 1 and the plug-in synth's A4 on step 1, in one pattern
    auto S = bb::model::demo();
    const auto kick = js::deepCopy (js::get (S, "channels")[0]);
    auto synth = bb::model::mkSampler ({}, "Synth");
    synth.getDynamicObject()->removeProperty ("smp");
    js::set (synth, "type", "vst3");
    js::set (synth, "id", "syn");
    js::set (synth, "rev", 0.0);
    js::set (synth, "dly", 0.0);
    js::set (kick, "rev", 0.0);
    js::set (kick, "dly", 0.0);
    js::set (S, "channels", juce::Array<juce::var> { kick, synth });
    auto pat = bb::model::curPat (S);
    js::set (pat, "data", js::object());
    juce::Array<juce::var> steps;
    for (int i = 0; i < 16; ++i)
        steps.add (i == 0 ? 1.0 : 0.0);
    js::set (bb::model::cell (pat, js::get (kick, "id").toString()), "steps", steps);
    js::set (bb::model::cell (pat, "syn"), "notes", juce::Array<juce::var> { js::obj ({ { "p", 69 }, { "s", 0.0 }, { "l", 4.0 }, { "v", .8 } }) });

    const auto render = [&] (bool synthOn, bool kickOn, bool withFx)
    {
        js::set (js::get (S, "channels")[0], "mute", ! kickOn);
        js::set (js::get (S, "channels")[1], "mute", ! synthOn);
        bb::engine::SongRenderOptions o;
        o.what = "pattern";
        o.sampleRate = sr;
        o.tail = false;
        o.bypassDynamics = true;
        auto voices = std::make_shared<bb::engine::PluginVoices>();
        (*voices)["syn"] = std::make_shared<bb::engine::PluginVoice> (make ("bb-test-synth", "BB Test Synth", sr));
        o.plugins = voices;
        if (withFx)
        {
            auto fx = std::make_shared<bb::engine::FxChains>();
            (*fx)["syn"].slots.push_back (std::make_shared<bb::engine::PluginFx> (make ("bb-test-gain", "BB Test Gain", sr)));
            o.fx = fx;
        }
        return bb::engine::renderSong (S, o).left;
    };
    const auto synthDry = render (true, false, false), synthFx = render (true, false, true), kickFx = render (false, true, true), kickDry = render (false, true, false);
    INFO ("synth starts at " << onset (synthDry) << " without its effect, " << onset (synthFx) << " with it; the kick at " << onset (kickDry) << " / " << onset (kickFx));
    REQUIRE (onset (synthDry) > 0);
    CHECK (onset (synthDry) == onset (synthFx));          // the effect's 64 samples are taken off
    CHECK (onset (kickFx) == onset (kickDry)); // and the kick (held back to match while playing) is where it always was
    CHECK (synthDry.size() == synthFx.size());
}
