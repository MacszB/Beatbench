#include "engine/Voices.h"

#include "engine/Engines.h"

#include "model/JsValue.h"

#include <cmath>

namespace bb::engine
{
namespace
{
using js::get;
using js::toNumber;
using js::truthy;
using BT = dsp::Biquad::Type;
using Slot = VoiceGraph::ParamSlot;
using Basic = dsp::PeriodicWave::Basic;

double orDefault (const juce::var& obj, const char* key, double d)
{
    const auto v = get (obj, key);
    return js::isNullish (v) ? d : toNumber (v);
}
double orZero (const juce::var& obj, const char* key)
{
    const auto v = get (obj, key);
    return truthy (v) ? toNumber (v) : 0.0;
}

// audio.js SYN: the legacy synths (bass, sub, lead, pluck, pad)
struct Syn
{
    std::vector<Basic> w;
    std::vector<double> det, lv;
    double a, d, s, r;
    double cutBase, cutTone; // cut: T => cutBase + cutTone * T
    double env, q, lvl;
};

const Syn& synFor (const juce::String& type)
{
    static const Syn bass { { Basic::sawtooth, Basic::square }, { 0, -1200 }, { 1, .7 }, .004, .15, .6, .08, 150, 2000, 2.5, 5, .42 };
    static const Syn sub { { Basic::sine, Basic::triangle }, { 0, 0 }, { 1, .18 }, .006, .2, .9, .08, 400, 1600, .3, .7, .55 };
    static const Syn lead { { Basic::sawtooth, Basic::sawtooth }, { -9, 9 }, { 1, 1 }, .01, .25, .7, .15, 700, 5000, 1.4, 2.5, .22 };
    static const Syn pluck { { Basic::square, Basic::triangle }, { 0, 1200 }, { 1, .8 }, .002, .16, 0, .12, 500, 5000, 4, 3.5, .3 };
    static const Syn pad { { Basic::sawtooth, Basic::sawtooth, Basic::sawtooth }, { -12, 0, 12 }, { 1, 1, 1 }, .35, .5, .8, .8, 400, 3000, .6, .8, .13 };
    if (type == "bass") return bass;
    if (type == "sub") return sub;
    if (type == "pluck") return pluck;
    if (type == "pad") return pad;
    return lead;
}
} // namespace

std::shared_ptr<const dsp::AudioData> VoiceContext::makeNoise (double sampleRate, dsp::JsRandom& random)
{
    auto d = std::make_shared<dsp::AudioData>();
    d->sampleRate = sampleRate;
    d->channels.assign (1, std::vector<float> (static_cast<size_t> (sampleRate * 2)));
    for (auto& v : d->channels[0]) // Math.random() * 2 - 1
        v = static_cast<float> (random.next() * 2 - 1);
    return d;
}

std::unique_ptr<VoiceGraph> makeLegacyVoice (const juce::var& ch, double t, double p, double dur, double vel, double bend,
                                             std::optional<double> toneOverride, double now, VoiceContext& cx)
{
    const double sr = cx.sampleRate;
    auto v = std::make_unique<VoiceGraph> (sr, now);
    auto& X = *v;
    const auto type = get (ch, "type").toString();

    const auto out = X.gain (1); // the voice's out gain, into strip.in
    X.connectOutput (out);

    p += orZero (ch, "tune");
    const double r = std::pow (2.0, (p - 60) / 12);
    const double T = toneOverride ? *toneOverride : orDefault (ch, "tone", .6);
    const double rm = .5 + 1.5 * orDefault (ch, "rel", 1.0 / 3);
    const double att = std::pow (orZero (ch, "att"), 2) * .8;

    const auto G = [&] { const auto g = X.gain (0); X.connect (g, out); return g; };
    const auto osc = [&] (Basic w, double f) { return X.oscillator (dsp::PeriodicWave::basic (w, sr), f); };
    const auto noise = [&] { return X.bufferSource (cx.noise, true); };
    const auto gainOf = [&] (VoiceGraph::NodeId g) -> dsp::AutomatedParam& { return X.param (g, Slot::gain); };
    const auto hit = [&] (VoiceGraph::NodeId g, double peak, double decay)
    {
        auto& a = gainOf (g);
        a.setValueAtTime (0, t);
        a.linearRampToValueAtTime (static_cast<float> (peak), t + .0015);
        a.exponentialRampToValueAtTime (.0008f, t + decay);
        a.setValueAtTime (0, t + decay + .005);
    };
    const auto bendTo = [&] (VoiceGraph::NodeId o, double base, double end)
    {
        auto& d = X.param (o, Slot::detune);
        d.setValueAtTime (static_cast<float> (base), t);
        if (bend != 0)
            d.linearRampToValueAtTime (static_cast<float> (base + bend * 100), end);
    };
    const auto bq = [&] (BT bt, double f, double q = .7) { return X.biquad (bt, std::min (f, 18000.0), q); };
    const auto f32 = [] (double x) { return static_cast<float> (x); };

    if (type == "kick")
    {
        const auto o = osc (Basic::sine, 160 * r), g = G();
        const double d = (.22 + .4 * T) * rm;
        X.param (o, Slot::frequency).setValueAtTime (f32 (165 * r), t);
        X.param (o, Slot::frequency).exponentialRampToValueAtTime (f32 (42 * r), t + .12);
        hit (g, vel, d);
        X.connect (o, g);
        X.start (o, t);
        X.stop (o, t + d + .02);
        const auto k = osc (Basic::triangle, 1300), kg = G();
        hit (kg, .18 * vel, .018);
        X.connect (k, kg);
        X.start (k, t);
        X.stop (k, t + .03);
    }
    else if (type == "snare")
    {
        const auto n = noise(), f = bq (BT::highpass, 900 + 1500 * T), g = G();
        const double d = (.14 + .1 * T) * rm;
        hit (g, .55 * vel, d);
        X.connect (n, f);
        X.connect (f, g);
        X.start (n, t, cx.nextRandom());
        X.stop (n, t + d + .02);
        const auto o = osc (Basic::triangle, 190 * r), g2 = G();
        X.param (o, Slot::frequency).setValueAtTime (f32 (205 * r), t);
        X.param (o, Slot::frequency).exponentialRampToValueAtTime (f32 (160 * r), t + .08);
        hit (g2, .55 * vel, .11 * rm);
        X.connect (o, g2);
        X.start (o, t);
        X.stop (o, t + .11 * rm + .02);
    }
    else if (type == "clap")
    {
        const auto n = noise(), f = bq (BT::bandpass, (900 + 1000 * T) * r, 1.3), g = G();
        const double tail = .26 * rm;
        X.connect (n, f);
        X.connect (f, g);
        auto& a = gainOf (g);
        a.setValueAtTime (0, t);
        for (double o : { 0.0, .011, .022 })
        {
            a.linearRampToValueAtTime (f32 (vel), t + o + .001);
            a.exponentialRampToValueAtTime (.12f, t + o + .009);
        }
        a.linearRampToValueAtTime (f32 (.8 * vel), t + .032);
        a.exponentialRampToValueAtTime (.0008f, t + tail);
        a.setValueAtTime (0, t + tail + .01);
        X.start (n, t, cx.nextRandom());
        X.stop (n, t + tail + .04);
    }
    else if (type == "rim")
    {
        const auto n = noise(), f = bq (BT::bandpass, 2400 * r, 4), g = G();
        hit (g, .5 * vel, .035 * rm);
        X.connect (n, f);
        X.connect (f, g);
        X.start (n, t, cx.nextRandom());
        X.stop (n, t + .05 * rm + .02);
        const auto o = osc (Basic::triangle, (1600 + 600 * T) * r), g2 = G();
        hit (g2, .35 * vel, .025);
        X.connect (o, g2);
        X.start (o, t);
        X.stop (o, t + .04);
        const auto o2 = osc (Basic::sine, 420 * r), g3 = G();
        hit (g3, .3 * vel, .05 * rm);
        X.connect (o2, g3);
        X.start (o2, t);
        X.stop (o2, t + .05 * rm + .02);
    }
    else if (type == "hat" || type == "openhat")
    {
        const auto n = noise(), f = bq (BT::highpass, (6000 + 3000 * T) * std::min (r, 1.6)), g = G();
        const double d = (type == "hat" ? .045 + .03 * T : .25 + .2 * T) * rm;
        hit (g, .42 * vel, d);
        X.connect (n, f);
        X.connect (f, g);
        X.start (n, t, cx.nextRandom());
        X.stop (n, t + d + .02);
    }
    else if (type == "shaker")
    {
        const auto n = noise(), f = bq (BT::bandpass, 6500 * std::min (r, 1.6), .9), g = G();
        const double d = (.07 + .1 * T) * rm;
        auto& a = gainOf (g);
        a.setValueAtTime (0, t);
        a.linearRampToValueAtTime (f32 (.32 * vel), t + .012);
        a.exponentialRampToValueAtTime (.0008f, t + d);
        a.setValueAtTime (0, t + d + .005);
        X.connect (n, f);
        X.connect (f, g);
        X.start (n, t, cx.nextRandom());
        X.stop (n, t + d + .02);
    }
    else if (type == "tom")
    {
        const auto o = osc (Basic::sine, 140 * r), g = G();
        const double d = (.25 + .3 * T) * rm;
        X.param (o, Slot::frequency).setValueAtTime (f32 (150 * r), t);
        X.param (o, Slot::frequency).exponentialRampToValueAtTime (f32 (80 * r), t + .3);
        hit (g, .8 * vel, d);
        X.connect (o, g);
        X.start (o, t);
        X.stop (o, t + d + .02);
    }
    else if (type == "keys")
    {
        const double f0 = 440 * std::pow (2.0, (p - 69) / 12), end = t + std::max (dur, .05), rel = .12 * rm;
        const auto car = osc (Basic::sine, f0), mod = osc (Basic::sine, f0), mg = X.gain (1), g = G();
        X.connect (mod, mg);
        X.connectParam (mg, car, Slot::frequency);
        X.param (mg, Slot::gain).setValueAtTime (f32 (f0 * (1.2 + 2 * T) * vel), t);
        X.param (mg, Slot::gain).setTargetAtTime (f32 (f0 * .25), t, .25);
        auto& a = gainOf (g);
        a.setValueAtTime (0, t);
        a.linearRampToValueAtTime (f32 (.3 * vel), t + .004 + att);
        a.setTargetAtTime (f32 (.3 * vel * .35), t + .004 + att, .5);
        a.setTargetAtTime (0, end, rel);
        X.connect (car, g);
        const auto tine = osc (Basic::sine, f0 * 4), tg = G();
        gainOf (tg).setValueAtTime (0, t);
        gainOf (tg).linearRampToValueAtTime (f32 (.07 * vel * (.3 + T)), t + .002);
        gainOf (tg).setTargetAtTime (0, t + .002, .06);
        X.connect (tine, tg);
        for (auto o : { car, mod, tine })
        {
            bendTo (o, 0, end);
            X.start (o, t);
            X.stop (o, end + rel * 8);
        }
    }
    else
    {
        const auto& P = synFor (type);
        const double f0 = 440 * std::pow (2.0, (p - 69) / 12), cut = P.cutBase + P.cutTone * T, a = P.a + att;
        const double end = t + std::max (dur, a + .01), rel = P.r * rm;
        const auto f = bq (BT::lowpass, cut, P.q), g = X.gain (1);
        X.connect (f, g);
        X.connect (g, out);
        X.param (f, Slot::frequency).setValueAtTime (f32 (std::min (cut * (1 + P.env), 18000.0)), t);
        X.param (f, Slot::frequency).setTargetAtTime (f32 (cut), t, P.d / 2);
        auto& ga = gainOf (g);
        ga.setValueAtTime (0, t);
        ga.linearRampToValueAtTime (f32 (P.lvl * vel), t + a);
        ga.setTargetAtTime (f32 (P.lvl * vel * P.s), t + a, P.d / 3);
        ga.setTargetAtTime (0, end, rel / 3);
        for (size_t i = 0; i < P.w.size(); ++i)
        {
            const auto o = osc (P.w[i], f0);
            bendTo (o, P.det[i], end);
            auto src = o;
            if (P.lv[i] != 1)
            {
                const auto lg = X.gain (P.lv[i]);
                X.connect (o, lg);
                src = lg;
            }
            X.connect (src, f);
            X.start (o, t);
            X.stop (o, end + rel * 2.5 + .05);
        }
    }
    X.finalize();
    return v;
}

std::unique_ptr<VoiceGraph> makeVoice (const juce::var& ch, const NoteTrigger& note, double now, VoiceContext& context,
                                       const model::SoundCatalog& sounds)
{
    const auto type = get (ch, "type").toString();
    if (type == "vocal" || type == "sampler")
        return nullptr; // vocal takes play as audio clips; the sampler comes with its phase
    const auto* S = sounds.find (type);
    if (S == nullptr)
        S = sounds.find ("lead");
    const double p = note.pitch ? *note.pitch : S->root;
    if (S->legacy())
        return makeLegacyVoice (ch, note.time, p, note.duration, note.velocity, note.bend, note.tone, now, context);
    return makeEngineVoice (ch, *S, note, p + orZero (ch, "tune"), now, context); // vctx(ch, S, t, p + (ch.tune || 0), ...)
}
} // namespace bb::engine
