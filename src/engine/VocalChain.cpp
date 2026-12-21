#include "engine/VocalChain.h"

#include "model/JsValue.h"

#include <cmath>

namespace bb::engine
{
namespace
{
constexpr double BW = -3.0103; // Q in dB: a Butterworth
void bq (dsp::Biquad& b, dsp::Biquad::Type t, double f, double q, double sr, double now)
{
    b.setType (t);
    b.frequency.setValue (static_cast<float> (std::min (f, 18000.0)));
    b.Q.setValue (static_cast<float> (q));
    b.prepare (sr, now);
}
std::vector<float> growlCurve (double k)
{
    std::vector<float> c (2048);
    const double d = 1 + k * 30;
    for (size_t i = 0; i < c.size(); ++i)
    {
        const double x = static_cast<double> (i) / (c.size() - 1) * 2 - 1;
        c[i] = static_cast<float> (std::tanh (x * d) / std::tanh (d));
    }
    return c;
}
std::vector<float> crushCurve (double k)
{
    std::vector<float> c (8192);
    const double L = std::pow (2.0, 11 - k * 8);
    for (size_t i = 0; i < c.size(); ++i)
    {
        const double x = static_cast<double> (i) / (c.size() - 1) * 2 - 1;
        c[i] = static_cast<float> (std::round (x * L) / L);
    }
    return c;
}
// the de-esser's gain: 1 below the threshold, then 4:1 on the sibilant band (at most -18 dB); input = level x8
std::vector<float> deessCurve (double k)
{
    std::vector<float> c (1024);
    const double T = .006 + (1 - k) * .05;
    for (size_t i = 0; i < c.size(); ++i)
    {
        const double e = std::max (0.0, static_cast<double> (i) / (c.size() - 1) * 2 - 1) / 8;
        c[i] = static_cast<float> (k <= 0 || e <= T ? 1.0 : std::max (.125, std::pow (T / e, .75)));
    }
    return c;
}
double fxOf (const juce::var& f, const char* k, double def = 0)
{
    const auto v = js::get (f, k);
    return js::isNullish (v) ? def : js::toNumber (v);
}
} // namespace

VocalChain::VocalChain (double sampleRate, double now) : sr (sampleRate)
{
    comp.prepare (sr, now);
    comp.knee.setValue (10);
    comp.attack.setValue (.004f);
    comp.release.setValue (.14f);
    for (auto* b : { &dsL1, &dsL2 })
        bq (*b, dsp::Biquad::Type::lowpass, 6200, BW, sr, now);
    for (auto* b : { &dsH1, &dsH2 })
        bq (*b, dsp::Biquad::Type::highpass, 6200, BW, sr, now);
    bq (dsEnv, dsp::Biquad::Type::lowpass, 28, BW, sr, now);
    bq (rHp, dsp::Biquad::Type::highpass, 520, .8, sr, now);
    bq (rLp, dsp::Biquad::Type::lowpass, 2900, .9, sr, now);
    bq (gLp, dsp::Biquad::Type::lowpass, 5200, .7, sr, now);
    bq (cLp, dsp::Biquad::Type::lowpass, 9000, .7, sr, now);
    bq (tLo, dsp::Biquad::Type::lowshelf, 350, .7, sr, now);
    bq (tHi, dsp::Biquad::Type::highshelf, 3200, .7, sr, now);
    bq (air, dsp::Biquad::Type::highshelf, 10000, .6, sr, now);
    std::vector<float> rect (1025);
    for (size_t i = 0; i < rect.size(); ++i)
        rect[i] = std::abs (static_cast<float> (i) / 512 - 1);
    dsRect.setCurve (rect.data(), static_cast<int> (rect.size()));
    gSh.setOversample (dsp::WaveShaper::Oversample::x2);
    for (auto* p : { &mk, &rDry, &rWet, &gDry, &gWet, &cDry, &cWet, &aDry, &aWet, &dW, &oscF })
        p->prepare (sr, now);
    d1.prepare (sr, 1, now);
    d2.prepare (sr, 1, now);
    d1.delayTime.setValue (.013f);
    d2.delayTime.setValue (.021f);
}

void VocalChain::set (const juce::var& fx, double t, bool bypass)
{
    // vset: Hold for original puts the live effects to neutral too
    const auto f = bypass ? juce::var() : fx;
    const auto at = [t] (dsp::AutomatedParam& p, double v) { p.setTargetAtTime (static_cast<float> (v), t, .02); };
    const double c = bypass ? 0 : fxOf (f, "comp", .45);
    at (comp.threshold, -6 - c * 30);
    at (comp.ratio, 1 + c * 7);
    at (mk, 1 + c * 1.1);
    if (const int k = static_cast<int> (std::lround (fxOf (f, "deess") * 40)); k != dk)
    {
        dk = k;
        const auto cv = deessCurve (k / 40.0);
        dsCurve.setCurve (cv.data(), static_cast<int> (cv.size()));
    }
    const double radio = fxOf (f, "radio"), growl = fxOf (f, "growl"), crush = fxOf (f, "crush"), alien = fxOf (f, "alien");
    at (rDry, 1 - radio);
    at (rWet, radio * 2.2);
    if (const int k = static_cast<int> (std::lround (growl * 20)); k != gk)
    {
        gk = k;
        const auto cv = growlCurve (growl);
        gSh.setCurve (cv.data(), static_cast<int> (cv.size()));
    }
    at (gDry, 1 - growl * .85);
    at (gWet, growl * .8);
    if (const int k = static_cast<int> (std::lround (crush * 18)); k != ck)
    {
        ck = k;
        const auto cv = crushCurve (k / 18.0);
        cSh.setCurve (cv.data(), static_cast<int> (cv.size()));
    }
    at (cDry, 1 - crush * .9);
    at (cWet, crush * .95);
    at (cLp.frequency, 12000 - crush * 7500);
    at (oscF, 55 + alien * 95);
    at (aDry, 1 - alien * .9);
    at (aWet, alien * 1.4);
    at (dW, fxOf (f, "double") * .62);
    at (tLo.gain, -fxOf (f, "tone") * 7);
    at (tHi.gain, fxOf (f, "tone") * 8);
    at (air.gain, fxOf (f, "air") * 9);
}

void VocalChain::process (const float* in, float* outL, float* outR, int n) noexcept
{
    float x[dsp::quantum], a[dsp::quantum], b[dsp::quantum], e[dsp::quantum], g[dsp::quantum], g2[dsp::quantum];
    std::copy (in, in + n, x);
    // compressor and make-up
    {
        const float* i1[] = { x };
        float* o1[] = { x };
        comp.process (i1, o1, 1, n);
        mk.process (g, n);
        for (int i = 0; i < n; ++i)
            x[i] *= g[i];
    }
    // de-esser: the band above ~6 kHz turned down by its own level
    {
        std::copy (x, x + n, a);
        std::copy (x, x + n, b);
        float* pa[] = { a };
        float* pb[] = { b };
        dsL1.process (pa, pa, 1, n);
        dsL2.process (pa, pa, 1, n);
        dsH1.process (pb, pb, 1, n);
        dsH2.process (pb, pb, 1, n);
        float* pe[] = { e };
        const float* pbc[] = { b };
        dsRect.process (pbc, pe, 1, n);
        dsEnv.process (pe, pe, 1, n);
        for (int i = 0; i < n; ++i)
            e[i] *= 8;
        dsCurve.process (pe, pe, 1, n);
        for (int i = 0; i < n; ++i)
            x[i] = a[i] + b[i] * e[i]; // dsG's gain is 0 plus the curve's output
    }
    // radio, growl, crush: each a dry/wet mix
    const auto mixWith = [n, &x] (dsp::AutomatedParam& dry, dsp::AutomatedParam& wet, float* w)
    {
        float d[dsp::quantum], ww[dsp::quantum];
        dry.process (d, n);
        wet.process (ww, n);
        for (int i = 0; i < n; ++i)
            x[i] = x[i] * d[i] + w[i] * ww[i];
    };
    {
        std::copy (x, x + n, a);
        float* pa[] = { a };
        rHp.process (pa, pa, 1, n);
        rLp.process (pa, pa, 1, n);
        mixWith (rDry, rWet, a);
    }
    {
        const float* px[] = { x };
        float* pa[] = { a };
        gSh.process (px, pa, 1, n);
        gLp.process (pa, pa, 1, n);
        mixWith (gDry, gWet, a);
    }
    {
        const float* px[] = { x };
        float* pa[] = { a };
        cSh.process (px, pa, 1, n);
        cLp.process (pa, pa, 1, n);
        mixWith (cDry, cWet, a);
    }
    // ring modulator: the signal times a sine
    {
        oscF.process (g2, n);
        for (int i = 0; i < n; ++i)
        {
            a[i] = x[i] * static_cast<float> (std::sin (ph));
            ph += 2 * juce::MathConstants<double>::pi * g2[i] / sr;
        }
        ph = std::fmod (ph, 2 * juce::MathConstants<double>::pi);
        mixWith (aDry, aWet, a);
    }
    // the doubler: two slowly wandering copies, one on each side
    float L[dsp::quantum], R[dsp::quantum];
    {
        d1.delayTime.setValue (static_cast<float> (.013 + .0016 * std::sin (l1)));
        d2.delayTime.setValue (static_cast<float> (.021 + .0019 * std::sin (l2)));
        l1 = std::fmod (l1 + 2 * juce::MathConstants<double>::pi * .63 * n / sr, 2 * juce::MathConstants<double>::pi);
        l2 = std::fmod (l2 + 2 * juce::MathConstants<double>::pi * .81 * n / sr, 2 * juce::MathConstants<double>::pi);
        const float* px[] = { x };
        float* pl[] = { a };
        float* pr[] = { b };
        d1.process (px, pl, 1, n);
        d2.process (px, pr, 1, n);
        dW.process (g, n);
        for (int i = 0; i < n; ++i)
        {
            L[i] = x[i] + a[i] * g[i];
            R[i] = x[i] + b[i] * g[i];
        }
    }
    // tone and air
    float* lr[] = { L, R };
    tLo.process (lr, lr, 2, n);
    tHi.process (lr, lr, 2, n);
    air.process (lr, lr, 2, n);
    for (int i = 0; i < n; ++i)
    {
        outL[i] += L[i];
        outR[i] += R[i];
    }
}
} // namespace bb::engine
