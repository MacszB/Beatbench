#include "model/VocalPresets.h"

#include "model/JsValue.h"
#include "model/Project.h"

namespace bb::model
{
namespace
{
// generated from vocals.js PRESETS
constexpr const char* presetsJson = R"bbjson([{"cat":"Tuning","name":"Natural","tune":{"on":true,"speed":0.12,"amt":0.6,"human":0.6,"flex":0.35,"natvib":1},"fx":{}},{"cat":"Tuning","name":"Soft tune","tune":{"on":true,"speed":0.045,"amt":1,"human":0.3,"natvib":0.6},"fx":{}},{"cat":"Tuning","name":"Flex tune","tune":{"on":true,"speed":0.015,"amt":1,"human":0.2,"flex":0.7,"natvib":1},"fx":{}},{"cat":"Tuning","name":"Hard tune","tune":{"on":true,"speed":0,"amt":1,"human":0,"natvib":0},"fx":{"comp":0.6}},{"cat":"Tuning","name":"Pop polish","tune":{"on":true,"speed":0.03,"amt":1,"human":0.25,"natvib":0.85},"fx":{"comp":0.65,"deess":0.55,"air":0.5,"tone":0.1}},{"cat":"Tuning","name":"Clean (no effects)","tune":{"on":false},"fx":{"comp":0,"deess":0,"air":0}},{"cat":"Character","name":"Hyperpop","tune":{"on":true,"speed":0,"amt":1,"human":0,"natvib":0},"fx":{"pitch":3,"formant":3,"octup":0.3,"double":0.55,"comp":0.7,"tone":0.35,"air":0.45,"crush":0.1}},{"cat":"Character","name":"Chipmunk","tune":{"on":false},"fx":{"pitch":7,"formant":7,"tone":0.2}},{"cat":"Character","name":"Kid","tune":{"on":true,"speed":0.05,"amt":0.8,"human":0.3},"fx":{"pitch":4,"formant":5}},{"cat":"Character","name":"Deep voice","tune":{"on":false},"fx":{"pitch":-5,"formant":-3,"tone":-0.2,"air":0}},{"cat":"Character","name":"Giant","tune":{"on":false},"fx":{"pitch":-10,"formant":-6,"octave":0.25,"tone":-0.3,"air":0}},{"cat":"Character","name":"Demon","tune":{"on":false},"fx":{"pitch":-7,"formant":-5,"growl":0.55,"octave":0.5,"tone":-0.25,"comp":0.7,"air":0}},{"cat":"Character","name":"Robot","tune":{"on":true,"speed":0,"amt":1,"human":0,"natvib":0},"fx":{"robot":1,"alien":0.35,"radio":0.15,"comp":0.6}},{"cat":"Character","name":"Vocoder","tune":{"on":true,"speed":0,"amt":1,"human":0,"natvib":0},"fx":{"vocoder":1,"comp":0.6,"double":0.3,"air":0.3}},{"cat":"Character","name":"Alien","tune":{"on":false},"fx":{"pitch":2,"formant":5,"alien":0.75,"vib":0.4,"vibRate":7.5}},{"cat":"Character","name":"Ghost","tune":{"on":true,"speed":0.08,"amt":0.8,"human":0.4},"fx":{"whisper":0.65,"octup":0.35,"formant":1.5,"vib":0.25,"tone":0.25,"double":0.4}},{"cat":"Effects","name":"Radio","tune":{"on":true,"speed":0.06,"amt":0.8,"human":0.4},"fx":{"radio":0.9,"growl":0.2,"comp":0.7}},{"cat":"Effects","name":"Telephone","tune":{"on":false},"fx":{"radio":1,"growl":0.35,"comp":0.8,"tone":0.3}},{"cat":"Effects","name":"Megaphone","tune":{"on":false},"fx":{"radio":0.8,"growl":0.6,"crush":0.15,"comp":0.85,"tone":0.4}},{"cat":"Effects","name":"Whisper","tune":{"on":false},"fx":{"whisper":1,"comp":0.5,"tone":0.3}},{"cat":"Effects","name":"Lo-fi","tune":{"on":true,"speed":0.08,"amt":0.7,"human":0.5},"fx":{"radio":0.5,"growl":0.25,"crush":0.3,"tone":-0.35,"air":0}},{"cat":"Effects","name":"Bitcrushed","tune":{"on":true,"speed":0.02,"amt":1,"human":0.2},"fx":{"crush":0.75,"comp":0.6,"tone":0.1}},{"cat":"Harmony","name":"Third above","tune":{"on":true,"speed":0.04,"amt":1,"human":0.3},"fx":{},"harm":{"a":"+3","level":0.55,"width":0.6,"loose":0.35}},{"cat":"Harmony","name":"Third below","tune":{"on":true,"speed":0.04,"amt":1,"human":0.3},"fx":{},"harm":{"a":"-3","level":0.5,"width":0.5,"loose":0.35}},{"cat":"Harmony","name":"Harmony stack","tune":{"on":true,"speed":0.04,"amt":1,"human":0.3},"fx":{"double":0.3},"harm":{"a":"+3","b":"+5","level":0.5,"width":0.8,"loose":0.4}},{"cat":"Harmony","name":"Octave stack","tune":{"on":true,"speed":0.03,"amt":1,"human":0.25},"fx":{},"harm":{"a":"+8","b":"-8","level":0.45,"width":0.7,"loose":0.25}},{"cat":"Harmony","name":"Choir","tune":{"on":true,"speed":0.08,"amt":0.9,"human":0.4},"fx":{"double":0.6,"vib":0.25},"harm":{"a":"+3","b":"-4","level":0.6,"width":1,"loose":0.65}}])bbjson";

juce::var merged (const juce::var& base, const juce::var& over)
{
    auto out = js::object();
    if (auto* o = base.getDynamicObject())
        for (auto& p : o->getProperties())
            js::set (out, p.name.toString(), p.value);
    if (auto* o = over.getDynamicObject())
        for (auto& p : o->getProperties())
            js::set (out, p.name.toString(), p.value);
    return out;
}
} // namespace

const juce::Array<juce::var>& vocalPresets()
{
    static const juce::Array<juce::var> list = [] { return *juce::JSON::parse (presetsJson).getArray(); }();
    return list;
}

void vocalPresetInto (juce::var& ch, const juce::var& p)
{
    const auto V = vox0();
    auto vox = js::get (ch, "vox");
    const auto t = js::get (vox, "tune");
    auto keep = js::object();
    for (auto k : { "key", "scale", "notes" })
        js::set (keep, k, js::get (t, k));
    auto off = js::object();
    js::set (off, "on", false);
    js::set (vox, "tune", merged (merged (merged (js::get (V, "tune"), off), js::get (p, "tune")), keep));
    // the effects all off but the polish ones at their defaults (fxBase)
    auto base = js::object();
    if (auto* o = js::get (V, "fx").getDynamicObject())
        for (auto& q : o->getProperties())
            js::set (base, q.name.toString(), 0);
    for (auto k : { "comp", "deess", "air", "vibRate" })
        js::set (base, k, js::get (js::get (V, "fx"), k));
    js::set (vox, "fx", merged (base, js::get (p, "fx")));
    {
        // the voice changer is on when the preset changes the voice, off when it doesn't
        bool changes = false;
        for (auto& k : voiceFxKeys())
            changes = changes || js::toNumber (js::get (js::get (vox, "fx"), k)) != 0;
        js::set (js::get (vox, "fx"), "on", changes);
    }
    js::set (vox, "harm", merged (js::get (V, "harm"), js::get (p, "harm")));
    js::set (vox, "preset", js::get (p, "name"));
}
juce::Array<juce::var> allVocalPresets (const juce::var& mine)
{
    auto all = vocalPresets();
    if (const auto* m = mine.getArray())
        for (auto& p : *m)
            if (p.isObject() && js::get (p, "name").toString().isNotEmpty())
            {
                auto q = js::deepCopy (p);
                js::set (q, "cat", "Mine");
                all.add (q);
            }
    return all;
}

void newVocalDefaults (juce::var& ch, const juce::String& presetName, bool clean, const juce::var& mine)
{
    auto vox = js::get (ch, "vox");
    for (auto& p : allVocalPresets (mine))
        if (js::get (p, "name").toString() == presetName)
        {
            if (presetName != js::get (vox, "preset").toString())
                vocalPresetInto (ch, p);
            break;
        }
    js::set (js::get (js::get (ch, "vox"), "clean"), "on", clean);
}

std::optional<juce::Array<juce::var>> saveVocalPreset (const juce::var& ch, const juce::String& name, const juce::var& mine)
{
    for (auto& p : vocalPresets())
        if (js::get (p, "name").toString().equalsIgnoreCase (name))
            return std::nullopt;
    const auto vox = js::get (ch, "vox");
    auto tune = js::deepCopy (js::get (vox, "tune"));
    if (auto* o = tune.getDynamicObject())
        for (auto k : { "key", "scale", "notes" })
            o->removeProperty (k);
    auto p = js::object();
    js::set (p, "name", name);
    js::set (p, "tune", tune);
    js::set (p, "fx", js::deepCopy (js::get (vox, "fx")));
    js::set (p, "harm", js::deepCopy (js::get (vox, "harm")));
    juce::Array<juce::var> out;
    if (const auto* m = mine.getArray())
        for (auto& x : *m)
            if (js::get (x, "name").toString() != name)
                out.add (x);
    out.add (p);
    return out;
}
const juce::StringArray& voiceFxKeys()
{
    static const juce::StringArray k { "pitch", "formant", "octave", "octup", "robot", "vocoder", "whisper", "growl", "crush", "radio", "alien", "vib", "double" };
    return k;
}

bool voiceChangerOn (const juce::var& vox)
{
    const auto on = js::get (js::get (vox, "fx"), "on");
    return on.isVoid() || on.isUndefined() || js::truthy (on);
}

juce::var effectiveFx (const juce::var& vox)
{
    const auto fx = js::get (vox, "fx");
    if (voiceChangerOn (vox) || ! fx.isObject())
        return fx;
    auto f = js::deepCopy (fx);
    for (auto& k : voiceFxKeys())
        if (js::has (f, k))
            js::set (f, k, 0.0);
    return f;
}

} // namespace bb::model
