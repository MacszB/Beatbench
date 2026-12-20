#pragma once

#include "engine/Voices.h"

namespace bb::engine
{
// The sound library's engines (audio.js ENG.*: va, metal, kick, membrane, snare, modal, fx,
// fm, e808, clap, ks, vox, noisy, organ) with their shared voice context (vctx: envelopes,
// bends, LFOs, tremolo, clicks, the vhp/vlp/crush/sat post-stage), ported line for line.
// `p` already includes the channel's tune. Returns nullptr for an unknown engine.
std::unique_ptr<VoiceGraph> makeEngineVoice (const juce::var& channel, const model::SoundInfo& sound, const NoteTrigger& note,
                                             double p, double now, VoiceContext& context);

// The engine names this build knows (for docs/ENGINES.md and the tests).
juce::StringArray engineNames();
} // namespace bb::engine
