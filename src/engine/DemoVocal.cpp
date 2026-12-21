#include "engine/DemoVocal.h"

#include "dsp/Oscillator.h"
#include "engine/VoiceGraph.h"
#include "model/JsValue.h"
#include "model/Lookup.h"

#include <cmath>

namespace bb::engine
{
std::vector<float> demoVocal (const juce::var& S, double sr)
{
    using PS = VoiceGraph::ParamSlot;
    const double beat = 60 / std::max (1.0, js::toNumber (js::get (S, "bpm")));
    const auto scale = js::get (S, "scale").toString();
    const int key = scale.isNotEmpty() && scale != "off" ? static_cast<int> (js::toNumber (js::get (S, "key"))) : 9;
    const auto* ivp = model::scaleSteps (scale);
    const auto& iv = ivp != nullptr ? *ivp : *model::scaleSteps ("minor");
    const int L = static_cast<int> (iv.size());
    const int root = 48 + ((key - 48) % 12 + 12) % 12 + (key < 5 ? 12 : 0);
    const int deg[] = { 4, 3, 2, 0, 2, 3, 4, 7, 4, 2 };
    const double len = 10 * beat + .5;

    VoiceGraph X (sr, 0);
    const auto osc = X.oscillator (dsp::PeriodicWave::basic (dsp::PeriodicWave::Basic::sawtooth, sr), 440);
    const auto src = X.gain (1), out = X.gain (0);
    // the vowels: four band-passes (Q 6, 9, 12, 12) at the formants, quieter as they go up
    VoiceGraph::NodeId fb[4];
    const double qs[] = { 6, 9, 12, 12 }, gs[] = { 1, .55, .3, .15 };
    for (int j = 0; j < 4; ++j)
    {
        fb[j] = X.biquad (dsp::Biquad::Type::bandpass, 350, qs[j]);
        const auto g = X.gain (gs[j]);
        X.connect (src, fb[j]);
        X.connect (fb[j], g);
        X.connect (g, out);
    }
    X.connect (osc, src);
    X.connectOutput (out);
    // breath: noise through a high-pass at 2.5 kHz, just before each note
    auto nb = std::make_shared<dsp::AudioData>();
    nb->sampleRate = sr;
    nb->channels.assign (1, std::vector<float> (static_cast<size_t> (sr)));
    juce::Random rnd;
    for (auto& v : nb->channels[0])
        v = rnd.nextFloat() * 2 - 1;
    const auto noise = X.bufferSource (nb, true);
    const auto nh = X.biquad (dsp::Biquad::Type::highpass, 2500, 1);
    const auto ng = X.gain (0);
    X.connect (noise, nh);
    X.connect (nh, ng);
    X.connectOutput (ng);

    static const double vow[5][4] = { { 730, 1090, 2440, 3400 }, { 570, 840, 2410, 3300 }, { 530, 1840, 2480, 3500 }, { 300, 2200, 2950, 3600 }, { 320, 870, 2240, 3300 } };
    const juce::String seq = "aoeaiuoaea", vowels = "aoeiu";
    auto& F = X.param (osc, PS::frequency);
    auto& G = X.param (out, PS::gain);
    auto& NG = X.param (ng, PS::gain);
    X.start (osc, 0);
    X.start (noise, 0);
    X.finalize();

    // rendered as it goes: each note's automation is scheduled just before it (a parameter holds a
    // fixed number of events, so the audio thread never allocates)
    std::vector<float> y (static_cast<size_t> (std::ceil (len * sr)), 0.0f);
    size_t pos = 0;
    const auto renderTo = [&] (double t)
    {
        const auto until = std::min (y.size(), static_cast<size_t> (std::max (0.0, t) * sr));
        while (pos + dsp::quantum <= until || (pos < y.size() && until == y.size()))
        {
            float q[dsp::quantum] {};
            const int n = static_cast<int> (std::min<size_t> (dsp::quantum, y.size() - pos));
            X.process (q, n);
            std::copy (q, q + n, y.begin() + static_cast<std::ptrdiff_t> (pos));
            pos += static_cast<size_t> (n);
        }
    };
    for (int i = 0; i < 10; ++i)
    {
        const double t = .2 + i * beat;
        renderTo (t - .08);
        const int d = deg[i], oct = static_cast<int> (std::floor (static_cast<double> (d) / L));
        const int note = root + iv[static_cast<size_t> (((d % L) + L) % L)] + 12 * oct;
        // a little out of tune, sliding up into each note, then a wobble
        const double off = (std::sin (i * 2.7) * 32 + 12) / 100, f = 440 * std::pow (2.0, (note - 69 + off) / 12), flat = f * std::pow (2.0, -.9 / 12);
        F.setValueAtTime (static_cast<float> (flat), t);
        F.linearRampToValueAtTime (static_cast<float> (f), t + .09);
        for (int k = 0; k < 8; ++k)
            F.linearRampToValueAtTime (static_cast<float> (f * std::pow (2.0, (k % 2 ? .3 : -.3) * std::min (1.0, k / 3.0) / 12)), t + .18 + k * .045);
        const auto* vw = vow[vowels.indexOfChar (seq[i])];
        for (int j = 0; j < 4; ++j)
            X.param (fb[j], PS::frequency).setTargetAtTime (static_cast<float> (vw[j]), t, .03);
        G.setTargetAtTime (.9f, t, .02);
        G.setTargetAtTime (0, t + beat * .82, .04);
        NG.setTargetAtTime (.08f, t - .03, .01);
        NG.setTargetAtTime (0, t + .02, .015);
    }
    renderTo (len + 1);
    float m = 0;
    for (auto v : y)
        m = std::max (m, std::abs (v));
    for (auto& v : y)
        v *= .7f / (m > 0 ? m : 1.0f);
    return y;
}
} // namespace bb::engine
