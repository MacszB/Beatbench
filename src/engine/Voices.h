#pragma once

#include "engine/Scheduler.h"
#include "engine/VoiceGraph.h"
#include "model/SoundCatalog.h"

#include <memory>
#include <random>

namespace bb::engine
{
// What every voice needs from the engine (audio.js E): the sample rate, the shared noise
// buffer (E.noiseBuf, 2 s of white noise), Math.random for noise start offsets.
struct VoiceContext
{
    double sampleRate = 48000;
    std::shared_ptr<const dsp::AudioData> noise;
    std::mt19937 random { 1 };
    double nextRandom() { return std::uniform_real_distribution<double> (0.0, 1.0) (random); }

    static std::shared_ptr<const dsp::AudioData> makeNoise (double sampleRate, std::mt19937& random);
};

// audio.js trig(): builds the voice for a note on a channel, or nullptr when the channel
// makes no sound this way (vocal tracks; sampler and engine sounds come in later phases).
// `now` is when the graph is built (no event of the note is earlier).
std::unique_ptr<VoiceGraph> makeVoice (const juce::var& channel, const NoteTrigger& note, double now, VoiceContext& context,
                                       const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());

// audio.js legacy(): the 14 original sounds (kick ... pad).
std::unique_ptr<VoiceGraph> makeLegacyVoice (const juce::var& channel, double t, double pitch, double duration, double velocity,
                                             double bend, std::optional<double> tone, double now, VoiceContext& context);
} // namespace bb::engine
