#include "engine/RenderOne.h"

#include "model/JsValue.h"

#include <cmath>

namespace bb::engine
{
std::vector<float> renderOne (const juce::String& type, const RenderOneOptions& o, const model::SoundCatalog& sounds)
{
    VoiceContext cx;
    cx.sampleRate = o.sampleRate;
    cx.random = dsp::JsRandom (o.seed);
    cx.noise = VoiceContext::makeNoise (o.sampleRate, cx.random);

    auto ch = js::object();
    js::set (ch, "id", "_r");
    js::set (ch, "type", type);
    js::set (ch, "tone", o.tone);
    js::set (ch, "rel", 1.0 / 3);
    js::set (ch, "att", 0.0);
    js::set (ch, "tune", 0.0);

    NoteTrigger note;
    note.channelId = "_r";
    note.time = o.start;
    note.pitch = o.pitch;
    note.duration = o.duration;
    note.velocity = o.velocity;
    note.step = o.step;

    std::vector<float> out (static_cast<size_t> (std::ceil (o.seconds * o.sampleRate)), 0.0f);
    auto voice = makeVoice (ch, note, 0.0, cx, sounds);
    if (voice == nullptr)
        return out;
    for (size_t offset = 0; offset < out.size(); offset += dsp::quantum)
        voice->process (out.data() + offset, static_cast<int> (std::min<size_t> (dsp::quantum, out.size() - offset)));
    return out;
}
} // namespace bb::engine
