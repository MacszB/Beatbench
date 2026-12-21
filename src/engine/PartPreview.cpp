#include "engine/PartPreview.h"

#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <cmath>

namespace bb::engine
{
std::pair<std::vector<float>, std::vector<float>> renderPart (const std::vector<PartVoice>& voices, const juce::var& project, double sr, double seconds)
{
    const auto len = static_cast<size_t> (std::ceil (seconds * sr / dsp::quantum) * dsp::quantum);
    std::vector<float> l (len), r (len);
    renderPartInto (voices, project, sr, l, r, {});
    return { std::move (l), std::move (r) };
}

void renderPartInto (const std::vector<PartVoice>& voices, const juce::var& project, double sr, std::vector<float>& l, std::vector<float>& r,
                     const std::function<bool (size_t)>& progress)
{
    // the project's master and tempo, with only the preview's strips
    auto S = js::deepCopy (project);
    juce::Array<juce::var> chans;
    int k = 0;
    for (auto& v : voices)
    {
        auto o = js::object();
        js::set (o, "id", "_part" + juce::String (++k));
        js::set (o, "vol", std::sqrt (.55)); // the strip's out gain is vol squared
        js::set (o, "rev", .08);
        js::set (o, "dly", 0.0);
        js::set (o, "tone", .6);
        js::set (o, "pan", 0.0);
        chans.add (model::mkCh (v.type, o));
    }
    js::set (S, "channels", chans);
    if (auto a = js::get (S, "asc"); a.isObject())
        js::set (a, "on", false);

    VoiceContext cx;
    cx.sampleRate = sr;
    cx.bpm = js::toNumber (S, "bpm");
    Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = VoiceContext::makeNoise (sr, cx.random);
    mixer.sync (S, 0, false);
    VoiceMixer vm (mixer, cx, model::SoundCatalog::builtIn());
    vm.setProject (S);
    k = 0;
    for (auto& v : voices)
    {
        const auto id = "_part" + juce::String (++k);
        for (auto& n : v.notes)
        {
            NoteTrigger t;
            t.channelId = id;
            t.time = .06 + n.t;
            t.pitch = n.p;
            t.duration = n.d;
            t.velocity = n.v;
            t.bend = n.b;
            t.step = false;
            vm.trigger (t);
        }
    }
    const size_t len = std::min (l.size(), r.size());
    float tl[dsp::quantum], tr[dsp::quantum];
    float* out[] = { tl, tr };
    for (size_t pos = 0; pos < len; pos += dsp::quantum)
    {
        std::fill (tl, tl + dsp::quantum, 0.0f);
        std::fill (tr, tr + dsp::quantum, 0.0f);
        vm.renderQuantum (out, 0, dsp::quantum);
        const size_t n = std::min<size_t> (dsp::quantum, len - pos);
        std::copy (tl, tl + n, l.begin() + static_cast<std::ptrdiff_t> (pos));
        std::copy (tr, tr + n, r.begin() + static_cast<std::ptrdiff_t> (pos));
        // a piece is about 0.1 s
        if (progress && ((pos / dsp::quantum) % 32 == 31 || pos + dsp::quantum >= len) && ! progress (pos + n))
            return;
    }
}
} // namespace bb::engine
