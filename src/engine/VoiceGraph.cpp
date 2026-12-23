#include "engine/VoiceGraph.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <functional>

namespace bb::engine
{
VoiceGraph::VoiceGraph (double sampleRate, double now) : sr (sampleRate), created (now), lastStop (now) {}

VoiceGraph::NodeId VoiceGraph::add (std::unique_ptr<Node> node)
{
    nodes.push_back (std::move (node));
    sorted = false;
    return static_cast<NodeId> (nodes.size() - 1);
}

VoiceGraph::NodeId VoiceGraph::oscillator (std::shared_ptr<const dsp::PeriodicWave> wave, double frequency)
{
    auto n = std::make_unique<Node>();
    n->kind = Kind::oscillator;
    n->osc = std::make_unique<dsp::Oscillator>();
    n->osc->frequency.setValue (static_cast<float> (frequency));
    n->osc->prepare (sr, created);
    n->osc->setWave (std::move (wave));
    return add (std::move (n));
}

VoiceGraph::NodeId VoiceGraph::bufferSource (std::shared_ptr<const dsp::AudioData> data, bool loop)
{
    auto n = std::make_unique<Node>();
    n->kind = Kind::bufferSource;
    n->src = std::make_unique<dsp::BufferSource>();
    n->src->prepare (sr, created);
    n->src->setBuffer (std::move (data));
    n->src->loop = loop;
    return add (std::move (n));
}

VoiceGraph::NodeId VoiceGraph::biquad (dsp::Biquad::Type type, double frequency, double q)
{
    auto n = std::make_unique<Node>();
    n->kind = Kind::biquad;
    n->filter = std::make_unique<dsp::Biquad>();
    n->filter->setType (type);
    n->filter->frequency.setValue (static_cast<float> (frequency));
    n->filter->Q.setValue (static_cast<float> (q));
    n->filter->prepare (sr, created);
    return add (std::move (n));
}

VoiceGraph::NodeId VoiceGraph::gain (double value)
{
    auto n = std::make_unique<Node>();
    n->kind = Kind::gain;
    n->gainParam = std::make_unique<dsp::AutomatedParam> (static_cast<float> (value));
    n->gainParam->prepare (sr, created);
    return add (std::move (n));
}

VoiceGraph::NodeId VoiceGraph::shaper (const std::vector<float>& curve, dsp::WaveShaper::Oversample oversample)
{
    auto n = std::make_unique<Node>();
    n->kind = Kind::shaper;
    n->waveShaper = std::make_unique<dsp::WaveShaper>();
    n->waveShaper->setCurve (curve.data(), static_cast<int> (curve.size()));
    n->waveShaper->setOversample (oversample);
    return add (std::move (n));
}

void VoiceGraph::connect (NodeId from, NodeId to)
{
    nodes[static_cast<size_t> (to)]->inputs.push_back (from);
    sorted = false;
}

void VoiceGraph::connectParam (NodeId from, NodeId to, ParamSlot slot)
{
    nodes[static_cast<size_t> (to)]->paramInputs.emplace_back (from, slot);
    sorted = false;
}

void VoiceGraph::connectOutput (NodeId from) { nodes[static_cast<size_t> (from)]->toOutput = true; }

dsp::AutomatedParam& VoiceGraph::param (NodeId id, ParamSlot slot)
{
    auto& n = *nodes[static_cast<size_t> (id)];
    switch (n.kind)
    {
        case Kind::oscillator: return slot == ParamSlot::detune ? n.osc->detune : n.osc->frequency;
        case Kind::bufferSource: return slot == ParamSlot::detune ? n.src->detune : n.src->playbackRate;
        case Kind::biquad:
            switch (slot)
            {
                case ParamSlot::Q: return n.filter->Q;
                case ParamSlot::gain: return n.filter->gain;
                case ParamSlot::detune: return n.filter->detune;
                case ParamSlot::frequency:
                case ParamSlot::playbackRate: break;
            }
            return n.filter->frequency;
        case Kind::gain:
        case Kind::shaper: break;
    }
    jassert (n.kind == Kind::gain);
    return *n.gainParam;
}

dsp::Oscillator& VoiceGraph::osc (NodeId id) { return *nodes[static_cast<size_t> (id)]->osc; }
dsp::BufferSource& VoiceGraph::source (NodeId id) { return *nodes[static_cast<size_t> (id)]->src; }

void VoiceGraph::start (NodeId id, double when, double offset)
{
    auto& n = *nodes[static_cast<size_t> (id)];
    if (n.osc != nullptr)
        n.osc->start (when);
    else if (n.src != nullptr)
        n.src->start (when, offset);
}

void VoiceGraph::stop (NodeId id, double when)
{
    auto& n = *nodes[static_cast<size_t> (id)];
    if (n.osc != nullptr)
        n.osc->stop (when);
    else if (n.src != nullptr)
        n.src->stop (when);
    lastStop = std::max (lastStop, when);
}

void VoiceGraph::finalize()
{
    // Depth-first topological order over audio and parameter inputs.
    order.clear();
    std::vector<int> state (nodes.size(), 0);
    std::function<void (NodeId)> visit = [&] (NodeId id)
    {
        auto& s = state[static_cast<size_t> (id)];
        if (s != 0)
            return; // done, or a cycle (voices have none)
        s = 1;
        for (auto in : nodes[static_cast<size_t> (id)]->inputs)
            visit (in);
        for (auto& [in, slot] : nodes[static_cast<size_t> (id)]->paramInputs)
            visit (in);
        s = 2;
        order.push_back (id);
    };
    for (NodeId i = 0; i < static_cast<NodeId> (nodes.size()); ++i)
        visit (i);
    sorted = true;
}

void VoiceGraph::process (float* out, int n) noexcept
{
    jassert (sorted); // finalize() first
    if (! sorted)
        return;

    float in[dsp::quantum], mod[dsp::quantum], mod2[dsp::quantum], bend[dsp::quantum];
    const bool bending = bendNow != 0 || bendTarget != 0;
    if (bending)
        for (int i = 0; i < n; ++i)
            bend[i] = static_cast<float> (bendNow + (bendTarget - bendNow) * (i + 1) / n);
    for (auto id : order)
    {
        auto& node = *nodes[static_cast<size_t> (id)];
        std::fill (in, in + n, 0.0f);
        for (auto src : node.inputs)
        {
            const auto& b = nodes[static_cast<size_t> (src)]->buffer;
            for (int i = 0; i < n; ++i)
                in[i] += b[i];
        }
        // parameter inputs: the first slot used goes in `mod`, detune (oscillators) in `mod2`
        bool hasMod = false, hasMod2 = false;
        std::fill (mod, mod + n, 0.0f);
        std::fill (mod2, mod2 + n, 0.0f);
        for (auto& [src, slot] : node.paramInputs)
        {
            const auto& b = nodes[static_cast<size_t> (src)]->buffer;
            float* m = slot == ParamSlot::detune && node.kind == Kind::oscillator ? mod2 : mod;
            (m == mod2 ? hasMod2 : hasMod) = true;
            for (int i = 0; i < n; ++i)
                m[i] += b[i];
        }

        float* y = node.buffer;
        switch (node.kind)
        {
            case Kind::oscillator:
                if (bending)
                {
                    for (int i = 0; i < n; ++i)
                        mod2[i] += bend[i];
                    hasMod2 = true;
                }
                node.osc->process (y, n, hasMod ? mod : nullptr, hasMod2 ? mod2 : nullptr);
                break;
            case Kind::bufferSource:
            {
                // one speed per call: in short pieces while it bends, so a slide doesn't step
                const int piece = bendNow != bendTarget ? 16 : n;
                for (int i = 0; i < n; i += piece)
                {
                    float* ch[] = { y + i };
                    const int k = std::min (piece, n - i);
                    node.src->liveBendCents = static_cast<float> (bendNow + (bendTarget - bendNow) * (i + k) / n);
                    node.src->process (ch, 1, k);
                }
                break;
            }
            case Kind::biquad:
            {
                const float* i[] = { in };
                float* o[] = { y };
                node.filter->process (i, o, 1, n, hasMod ? mod : nullptr); // an LFO into its frequency
                break;
            }
            case Kind::gain:
            {
                float g[dsp::quantum];
                node.gainParam->process (g, n, hasMod ? mod : nullptr);
                for (int i = 0; i < n; ++i)
                    y[i] = in[i] * g[i];
                break;
            }
            case Kind::shaper:
            {
                const float* i[] = { in };
                float* o[] = { y };
                node.waveShaper->process (i, o, 1, n);
                break;
            }
        }
        if (node.toOutput)
            for (int i = 0; i < n; ++i)
                out[i] += y[i];
    }
    bendNow = bendTarget;
}
} // namespace bb::engine
