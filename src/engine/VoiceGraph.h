#pragma once

#include "dsp/Biquad.h"
#include "dsp/BufferSource.h"
#include "dsp/Oscillator.h"
#include "dsp/Primitives.h"

#include <memory>
#include <vector>

namespace bb::engine
{
// One note's own little Web Audio graph (what audio.js builds per trig): sources,
// filters, gains and shapers, audio connections between them, audio-rate connections
// into parameters (FM, vibrato), and the nodes that feed the voice's output. Build it off
// the audio thread (it allocates); process() does not allocate. Mono, as the voices are.
class VoiceGraph
{
public:
    using NodeId = int;
    enum class ParamSlot { frequency, detune, gain, Q, playbackRate };

    VoiceGraph (double sampleRate, double now);

    // Nodes (audio.js names in brackets). Parameters start at their Web Audio defaults or
    // the given value; schedule them through param().
    NodeId oscillator (std::shared_ptr<const dsp::PeriodicWave> wave, double frequency); // [osc(type, f)]
    NodeId bufferSource (std::shared_ptr<const dsp::AudioData> data, bool loop);           // [noise()]
    NodeId biquad (dsp::Biquad::Type type, double frequency, double q);                    // [bq(type, f, q)]
    NodeId gain (double value);                                                            // [createGain]
    NodeId shaper (const std::vector<float>& curve, dsp::WaveShaper::Oversample oversample);

    void connect (NodeId from, NodeId to);
    void connectParam (NodeId from, NodeId to, ParamSlot slot); // an audio-rate input added to the param
    void connectOutput (NodeId from);                           // into the voice's output

    dsp::AutomatedParam& param (NodeId node, ParamSlot slot);
    dsp::Oscillator& osc (NodeId node);
    dsp::BufferSource& source (NodeId node);

    // Source start/stop, as in Web Audio (offset in seconds, buffer sources only).
    void start (NodeId node, double when, double offset = 0.0);
    void stop (NodeId node, double when);

    // When the voice is silent for good: its last source stop plus a short tail.
    double endTime() const noexcept { return lastStop + 0.05; }
    void endAt (double t) noexcept { lastStop = t; } // a note cut short (its sources stop by then)

    // Orders the nodes (allocates): call once the graph is built, before process().
    void finalize();

    // Live MIDI pitch bend (cents) for the whole voice: oscillators glide to it over the next quantum,
    // buffer sources take it per quantum. Render thread.
    void setLiveBend (double cents) noexcept { bendTarget = cents; }

    // The same, from the start (a note that begins on its way from another one).
    void startBend (double cents) noexcept { bendNow = bendTarget = cents; }

    // Adds the next n (<= quantum) samples of the voice's output to `out`.
    void process (float* out, int n) noexcept;

private:
    enum class Kind { oscillator, bufferSource, biquad, gain, shaper };
    struct Node
    {
        Kind kind;
        std::unique_ptr<dsp::Oscillator> osc;
        std::unique_ptr<dsp::BufferSource> src;
        std::unique_ptr<dsp::Biquad> filter;
        std::unique_ptr<dsp::AutomatedParam> gainParam;
        std::unique_ptr<dsp::WaveShaper> waveShaper;
        std::vector<NodeId> inputs;
        std::vector<std::pair<NodeId, ParamSlot>> paramInputs;
        float buffer[dsp::quantum] {};
        bool toOutput = false;
    };
    NodeId add (std::unique_ptr<Node> node);

    double sr, created;
    double lastStop = 0;
    double bendNow = 0, bendTarget = 0;
    std::vector<std::unique_ptr<Node>> nodes;
    std::vector<NodeId> order; // inputs before the nodes they feed
    bool sorted = false;
};
} // namespace bb::engine
