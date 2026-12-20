#pragma once

#include "engine/Voices.h"

#include <vector>

namespace bb::engine
{
// audio.js A.renderOne: one sound on its own, without the mixer, for level checks and the
// golden comparison: trig({id:'_r', type, tone, rel:1/3, att:0, tune:0}, .01, p, dur, vel, 0, step)
// into a mono buffer of ceil(sec * sr) samples.
struct RenderOneOptions
{
    std::optional<double> pitch; // null: the sound's root
    double duration = .6, seconds = 3, sampleRate = 44100, velocity = .85, tone = .6;
    bool step = true;
    unsigned seed = 1; // noise buffer and offsets (Math.random in the web app)
    double start = .01; // when the note starts (renderOne uses .01)
};

std::vector<float> renderOne (const juce::String& type, const RenderOneOptions& options = {},
                              const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());
} // namespace bb::engine
