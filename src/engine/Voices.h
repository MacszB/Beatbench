#pragma once

#include "engine/Scheduler.h"
#include "engine/VoiceGraph.h"
#include "dsp/JsRandom.h"
#include "model/SoundCatalog.h"

#include <map>
#include <memory>

namespace bb::engine
{
// What every voice needs from the engine (audio.js E): the sample rate, the shared noise
// buffer (E.noiseBuf, 2 s of white noise), Math.random for noise start offsets.
struct VoiceContext
{
    double sampleRate = 48000;
    double bpm = 120; // B.S.bpm (fx lengths are in beats)
    std::shared_ptr<const dsp::AudioData> noise;
    dsp::JsRandom random { 1 };
    double nextRandom() { return random.next(); }
    std::map<juce::String, int> turns; // recorded drums: which of its recordings a sound plays next

    static std::shared_ptr<const dsp::AudioData> makeNoise (double sampleRate, dsp::JsRandom& random);
};

// audio.js trig(): builds the voice for a note on a channel, or nullptr when the channel
// makes no sound this way (vocal tracks; the sampler comes in a later phase).
// `now` is when the graph is built (no event of the note is earlier).
std::unique_ptr<VoiceGraph> makeVoice (const juce::var& channel, const NoteTrigger& note, double now, VoiceContext& context,
                                       const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());

// audio.js legacy(): the 14 original sounds (kick ... pad).
std::unique_ptr<VoiceGraph> makeLegacyVoice (const juce::var& channel, double t, double pitch, double duration, double velocity,
                                             double bend, std::optional<double> tone, double now, VoiceContext& context);
} // namespace bb::engine
