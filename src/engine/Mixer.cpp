#include "engine/Mixer.h"
#include "engine/Profile.h"

#include <optional>
#include "model/VocalPresets.h"
#include "model/Sidechain.h"
#include "model/Project.h"

#include "model/JsValue.h"

#include <cmath>
#include <set>

namespace bb::engine
{
namespace
{
using js::get;
using js::toNumber;

// bq(type, f, q = .7): frequency capped at 18 kHz
void bq (dsp::Biquad& b, dsp::Biquad::Type type, double f, double q = .7)
{
    b.setType (type);
    b.frequency.setValue (static_cast<float> (std::min (f, 18000.0)));
    b.Q.setValue (static_cast<float> (q));
}

// `x || 0` for a numeric field
double numOr0 (const juce::var& obj, const char* key)
{
    const double v = toNumber (obj, key);
    return std::isfinite (v) && v != 0 ? v : 0.0;
}
} // namespace

std::vector<float> driveCurve (double d)
{
    const double k = 1 + d * 24, tk = std::tanh (k);
    const int n = 2048;
    std::vector<float> c (n);
    for (int i = 0; i < n; ++i)
    {
        const double x = static_cast<double> (i) / (n - 1) * 2 - 1;
        c[static_cast<size_t> (i)] = static_cast<float> (std::tanh (k * x) / tk);
    }
    return c;
}

std::vector<float> clipCurve (const juce::String& mode)
{
    const int n = 4096;
    const double ceil = .97;
    std::vector<float> c (n);
    for (int i = 0; i < n; ++i)
    {
        const double x = static_cast<double> (i) / (n - 1) * 2 - 1;
        c[static_cast<size_t> (i)] = static_cast<float> (mode == "hard" ? std::max (-ceil, std::min (ceil, x))
                                                                        : ceil * std::tanh (1.6 * x) / std::tanh (1.6));
    }
    return c;
}

std::vector<std::vector<float>> reverbImpulse (double sampleRate, double seconds, dsp::JsRandom& random)
{
    const int n = static_cast<int> (sampleRate * seconds); // ac.sampleRate * sec | 0
    const double fade = sampleRate * .012;
    std::vector<std::vector<float>> ir (2, std::vector<float> (static_cast<size_t> (n)));
    for (auto& ch : ir)
        for (int i = 0; i < n; ++i)
            ch[static_cast<size_t> (i)] = static_cast<float> ((random.next() * 2 - 1) * std::pow (1 - static_cast<double> (i) / n, 2.6)
                                                              * std::min (1.0, i / fade));
    return ir;
}

// ---------------------------------------------------------------------------
Strip::Strip (double sampleRate, double now)
    : dk (1.0f), out (1.0f), rs (1.0f), ds (1.0f)
{
    bq (lo, dsp::Biquad::Type::lowshelf, 180);
    bq (mid, dsp::Biquad::Type::peaking, 1100, .8);
    bq (hi, dsp::Biquad::Type::highshelf, 5200);
    for (auto* b : { &lo, &mid, &hi })
        b->prepare (sampleRate, now);
    drive.setOversample (dsp::WaveShaper::Oversample::x2);
    hz.prepare (sampleRate, 1, now);
    pan.prepare (sampleRate, now);
    for (auto* p : { &dk, &out, &rs, &ds })
        p->prepare (sampleRate, now);
    // the crossover for a sidechain on the lows or highs: two Butterworths a side (Q in dB, -3.01)
    for (int i = 0; i < 4; ++i)
    {
        bq (bf[i], i < 2 ? dsp::Biquad::Type::lowpass : dsp::Biquad::Type::highpass, 200, -3.0103);
        bf[i].prepare (sampleRate, now);
    }
}

void Strip::setCrossover (double f)
{
    if (std::abs (f - xover) < 1e-9)
        return;
    xover = f;
    for (auto& b : bf)
        b.frequency.setValue (static_cast<float> (f));
}

void Strip::setDrive (double d)
{
    if (std::abs (d - driveValue) < .004)
        return;
    driveValue = d;
    if (d < .01)
    {
        drive.setCurve (nullptr, 0);
    }
    else
    {
        // driveCurve caches by round(d * 200): the first d with a key keeps its curve
        auto& c = curveCache[static_cast<int> (js::jsRound (d * 200))];
        if (c.empty())
            c = driveCurve (d);
        drive.setCurve (c.data(), static_cast<int> (c.size()));
    }
    driveBase = 1 / (1 + 1.1 * d);
}

void Strip::process (int n, StereoBlock& master, StereoBlock& reverb, StereoBlock& delay, const SongTime& song, double sampleRate) noexcept
{
    auto* io = input.channels();
    lo.process (io, io, 2, n);
    mid.process (io, io, 2, n);
    hi.process (io, io, 2, n);
    drive.process (io, io, 2, n);
    // VST3 effects, then the delay that keeps this strip in time with the most delayed one
    if (fx != nullptr)
        fx->process (input.l, input.r, n, song, sampleRate, 0);
    if (comp > 0)
    {
        if (compL.empty())
        {
            compL.assign (1 << 15, 0.0f); // (made once, on the first quantum that needs it)
            compR.assign (1 << 15, 0.0f);
        }
        const int mask = (1 << 15) - 1, d = std::min (comp, mask);
        for (int i = 0; i < n; ++i)
        {
            compL[static_cast<size_t> (compPos)] = input.l[i];
            compR[static_cast<size_t> (compPos)] = input.r[i];
            const auto k = static_cast<size_t> ((compPos - d) & mask);
            input.l[i] = compL[k];
            input.r[i] = compR[k];
            compPos = (compPos + 1) & mask;
        }
    }

    float g[quantum];
    dk.process (g, n, ascBand == 0 ? ascMod : nullptr);
    for (int i = 0; i < n; ++i)
    {
        input.l[i] *= g[i];
        input.r[i] *= g[i];
    }
    if (ascBand != 0 && ascMod != nullptr)
    {
        // only the lows (or highs) duck: split, scale one side, sum (a flat Linkwitz-Riley pair)
        float* lo2[] = { bandL[0], bandL[1] };
        float* hi2[] = { bandH[0], bandH[1] };
        bf[0].process (io, lo2, 2, n);
        bf[1].process (lo2, lo2, 2, n);
        bf[2].process (io, hi2, 2, n);
        bf[3].process (hi2, hi2, 2, n);
        for (int i = 0; i < n; ++i)
        {
            const float gl = ascBand == 1 ? 1 + ascMod[i] : 1.0f, gh = ascBand == 2 ? 1 + ascMod[i] : 1.0f;
            input.l[i] = bandL[0][i] * gl + bandH[0][i] * gh;
            input.r[i] = bandL[1][i] * gl + bandH[1][i] * gh;
        }
    }

    float* right[] = { input.r };
    hz.process (right, right, 1, n);
    pan.process (io, 2, io, n);

    float o[quantum], r[quantum], d[quantum];
    out.process (o, n);
    rs.process (r, n);
    ds.process (d, n);
    for (int i = 0; i < n; ++i)
    {
        const float l = input.l[i] * o[i], rr = input.r[i] * o[i];
        master.l[i] += l;
        master.r[i] += rr;
        peakL = std::max (peakL, std::abs (l));
        peakR = std::max (peakR, std::abs (rr));
        lastOut[i] = .5f * (l + rr);
        input.l[i] = l;
        input.r[i] = rr;
        reverb.l[i] += l * r[i];
        reverb.r[i] += rr * r[i];
        delay.l[i] += l * d[i];
        delay.r[i] += rr * d[i];
    }
    if (probe != nullptr)
        probe->add (input.l, input.r, n);
    input.clear (n);
}

// ---------------------------------------------------------------------------
void Mixer::prepare (double sampleRate, double startTime, dsp::JsRandom& random)
{
    sr = sampleRate;
    startSeconds = startTime;
    samplesDone = 0;
    now = startTime;
    strips.clear();

    // width matrix and gains start at the GainNode default, 1
    for (auto* p : { &LL, &RL, &LR, &RR, &cpre, &master })
    {
        *p = dsp::AutomatedParam (1.0f);
        p->prepare (sampleRate, startTime);
    }

    glue.prepare (sampleRate, startTime);
    glue.threshold.setValue (-16);
    glue.ratio.setValue (2.5f);
    glue.attack.setValue (.012f);
    glue.release.setValue (.2f);
    glue.knee.setValue (8);
    clipper.setOversample (dsp::WaveShaper::Oversample::x4);
    clipper.setCurve (nullptr, 0);
    clipMode = {};
    limiter.prepare (sampleRate, startTime);
    limiter.threshold.setValue (-1.5f);
    limiter.ratio.setValue (20);
    limiter.attack.setValue (.002f);
    limiter.release.setValue (.08f);
    limiter.knee.setValue (0);
    finish.prepare (sampleRate);
    finishOn = false;

    bq (revHp, dsp::Biquad::Type::highpass, 220);
    bq (revLp, dsp::Biquad::Type::lowpass, 6500);
    revHp.prepare (sampleRate, startTime);
    revLp.prepare (sampleRate, startTime);
    reverb.setImpulseResponse (reverbImpulse (sampleRate, 2.6, random), sampleRate, true);

    delayLine = dsp::Delay (2.0);
    delayLine.prepare (sampleRate, 2, startTime);
    delayLine.setMinimumDelay (quantum / sampleRate); // a delay in a cycle (spec)
    bq (delayLp, dsp::Biquad::Type::lowpass, 3200);
    delayLp.prepare (sampleRate, startTime);
}

Strip& Mixer::strip (const juce::String& id)
{
    auto& s = strips[id];
    if (s == nullptr)
        s = std::make_shared<Strip> (sr, now);
    return *s;
}

Strip* Mixer::findStrip (const juce::String& id) noexcept
{
    const auto it = strips.find (id);
    return it == strips.end() ? nullptr : it->second.get();
}

void Mixer::sync (const juce::var& S, double t, bool isPlaying)
{
    const auto* channels = get (S, "channels").getArray();
    if (channels == nullptr)
        return;

    bool solo = false;
    std::set<juce::String> ids;
    for (auto& c : *channels)
    {
        solo = solo || js::truthy (get (c, "solo"));
        ids.insert (get (c, "id").toString());
    }
    for (auto it = strips.begin(); it != strips.end();)
    {
        if (ids.count (it->first) != 0 || it->first.startsWith ("_"))
            ++it;
        else if (it->second.use_count() == 1)
            it = strips.erase (it);
        else
        {
            // a deleted channel (or a new project) with notes still ringing: they fade out, and a later sync removes it
            auto& s = *it->second;
            s.out.setTargetAtTime (0, t, .015);
            s.rs.setTargetAtTime (0, t, .015);
            s.ds.setTargetAtTime (0, t, .015);
            ++it;
        }
    }

    for (auto& c : *channels)
    {
        auto& s = strip (get (c, "id").toString());
        const bool audible = ! js::truthy (get (c, "mute")) && (! solo || js::truthy (get (c, "solo")));
        const double vol = toNumber (c, "vol");
        s.out.setTargetAtTime (static_cast<float> (audible ? vol * vol : 0), t, .015);
        s.pan.pan.setTargetAtTime (static_cast<float> (toNumber (c, "pan")), t, .015);
        s.rs.setTargetAtTime (static_cast<float> (toNumber (c, "rev")), t, .015);
        s.ds.setTargetAtTime (static_cast<float> (toNumber (c, "dly") * .8), t, .015);
        const auto eq = get (c, "eq");
        s.lo.gain.setTargetAtTime (static_cast<float> (toNumber (eq[0])), t, .02);
        s.mid.gain.setTargetAtTime (static_cast<float> (toNumber (eq[1])), t, .02);
        s.hi.gain.setTargetAtTime (static_cast<float> (toNumber (eq[2])), t, .02);
        s.setDrive (numOr0 (c, "drv"));
        s.hz.delayTime.setTargetAtTime (static_cast<float> (numOr0 (c, "wid") * .014), t, .02);
        if (! isPlaying)
            s.dk.setTargetAtTime (static_cast<float> (s.base()), t, .02);
        if (get (c, "type").toString() == "vocal")
        {
            auto& v = vchains[get (c, "id").toString()];
            if (v == nullptr)
                v = std::make_unique<VocalChain> (sr, now);
            v->set (model::effectiveFx (get (c, "vox")), t, vocalBypass);
        }
    }
    for (auto it = vchains.begin(); it != vchains.end();)
        it = ids.count (it->first) == 0 ? vchains.erase (it) : std::next (it);
    ascSync (S, t);

    master.setTargetAtTime (static_cast<float> (toNumber (S, "master")), t, .015);
    const auto mwid = get (S, "mwid");
    const double w = js::isNullish (mwid) ? 1.0 : toNumber (mwid), a = (1 + w) / 2, b = (1 - w) / 2;
    LL.setTargetAtTime (static_cast<float> (a), t, .02);
    RR.setTargetAtTime (static_cast<float> (a), t, .02);
    LR.setTargetAtTime (static_cast<float> (b), t, .02);
    RL.setTargetAtTime (static_cast<float> (b), t, .02);

    {
        const auto f = get (S, "finish");
        const bool on = js::truthy (f) && js::truthy (get (f, "on"));
        if (on)
        {
            dsp::MasterStage::Settings m;
            const auto eq = get (f, "eq");
            for (int i = 0; i < 4 && i < eq.size(); ++i)
                if (const double v = toNumber (eq[i]); std::isfinite (v))
                    m.eq[static_cast<size_t> (i)] = juce::jlimit (-12.0, 12.0, v);
            m.gain = juce::jlimit (-24.0, 30.0, numOr0 (f, "gain"));
            m.ceiling = js::isNullish (get (f, "ceil")) ? -1.0 : juce::jlimit (-12.0, 0.0, numOr0 (f, "ceil"));
            finish.set (m, t, finishOn);
            if (! finishOn)
                finish.reset();
        }
        else if (finishOn)
            limiter.reset();
        finishOn = on;
    }

    const auto clip = get (S, "clip");
    const juce::String cm = js::truthy (clip) ? get (clip, "mode").toString() : juce::String ("off");
    if (cm != clipMode)
    {
        clipMode = cm;
        if (cm == "off")
        {
            clipper.setCurve (nullptr, 0);
        }
        else
        {
            const auto curve = clipCurve (cm);
            clipper.setCurve (curve.data(), static_cast<int> (curve.size()));
        }
    }
    const auto drive = get (clip, "drive");
    cpre.setTargetAtTime (static_cast<float> (cm == "off" ? 1 : 1 + 3 * (js::isNullish (drive) ? .3 : toNumber (drive))), t, .02);
    delayLine.delayTime.setTargetAtTime (static_cast<float> (std::min (1.9, 60 / toNumber (S, "bpm") * .75)), t, .05);
}

void Mixer::setParam (const juce::String& id, ScheduleTarget::Param which, double value, double t, double tc)
{
    using P = ScheduleTarget::Param;
    const auto v = static_cast<float> (value);
    if (which == P::master)
    {
        master.setTargetAtTime (v, t, tc);
        return;
    }
    if (which == P::ascamt)
    {
        // applyAuto 'ascamt': only while the sidechain is on (and not held off)
        if (ascOn && ! ascBypassed)
            ascBus.setTargetAtTime (v, t, tc);
        return;
    }
    auto& s = strip (id);
    switch (which)
    {
        case P::out: s.out.setTargetAtTime (v, t, tc); break;
        case P::pan: s.pan.pan.setTargetAtTime (v, t, tc); break;
        case P::rs: s.rs.setTargetAtTime (v, t, tc); break;
        case P::ds: s.ds.setTargetAtTime (v, t, tc); break;
        case P::lo: s.lo.gain.setTargetAtTime (v, t, tc); break;
        case P::mid: s.mid.gain.setTargetAtTime (v, t, tc); break;
        case P::hi: s.hi.gain.setTargetAtTime (v, t, tc); break;
        case P::hz: s.hz.delayTime.setTargetAtTime (v, t, tc); break;
        case P::master:
        case P::ascamt: break;
    }
}

void Mixer::setDrive (const juce::String& id, double drive) { strip (id).setDrive (drive); }

void Mixer::duck (const juce::String& id, double t, double amount, double release)
{
    // audio.js env(s, t, amt, rel, 'manual'): {att .009, hold .025, k 3}
    constexpr double att = .009, hold = .025, k = 3;
    auto& s = strip (id);
    s.dk.setTargetAtTime (static_cast<float> (s.base() * (1 - amount)), t, att / 3 + .0004);
    s.dk.setTargetAtTime (static_cast<float> (s.base()), t + att + hold, std::max (.005, release / k));
}

void Mixer::process (float* const* out, int numSamples) noexcept
{
    for (int offset = 0; offset < numSamples; offset += quantum)
        processQuantum (out, offset, std::min (quantum, numSamples - offset));
}

void Mixer::ascSync (const juce::var& S, double t)
{
    const auto a = model::ascOf (S);
    ascOn = js::truthy (get (a, "on"));
    const auto bandName = get (a, "band").toString();
    const int mode = bandName == "low" ? 1 : bandName == "high" ? 2 : 0;
    const double f = std::clamp (js::isNullish (get (a, "xover")) ? 180.0 : toNumber (a, "xover"), 30.0, 8000.0);
    ascAmt = js::isNullish (get (a, "amt")) ? .6 : toNumber (a, "amt");
    ascVel = js::truthy (get (a, "vel"));
    ascOff = js::isNullish (get (a, "off")) ? 0 : toNumber (a, "off");
    ascBus.setTargetAtTime (static_cast<float> (ascOn && ! ascBypassed ? ascAmt : 0), t, .02);
    // the curve as a control signal: 8 kHz, len steps long, then a 12 ms glide back up
    const double L = (js::isNullish (get (a, "len")) ? 2 : toNumber (a, "len")) * model::stepSec (S);
    ascLenSec = L;
    const auto key = juce::JSON::toString (get (a, "curve"), true) + "|" + juce::String (L, 5);
    if (key != ascKey)
    {
        ascKey = key;
        const auto pts = model::curvePoints (get (a, "curve"));
        const int len = std::max (2, static_cast<int> (std::ceil (L * 8000))), tail = static_cast<int> (std::ceil (.012 * 8000));
        ascBuf.assign (static_cast<size_t> (len + tail), 0.0f);
        for (int i = 0; i < len; ++i)
            ascBuf[static_cast<size_t> (i)] = static_cast<float> (model::ascCurve (pts, i / static_cast<double> (len - 1)) - 1);
        const float last = ascBuf[static_cast<size_t> (len - 1)];
        for (int i = 0; i < tail; ++i)
            ascBuf[static_cast<size_t> (len + i)] = last * (1 - (i + 1) / static_cast<float> (tail));
    }
    // the targets: their depth (times the drive compensation when it is the whole volume)
    std::map<juce::String, juce::var> want;
    if (ascOn)
        for (auto& c : model::ascTargets (S, a))
            want[get (c, "id").toString()] = c;
    for (auto it = ascTg.begin(); it != ascTg.end();)
    {
        if (want.count (it->first) == 0 || findStrip (it->first) == nullptr || it->second.mode != mode)
        {
            if (auto* s = findStrip (it->first))
            {
                s->ascMod = nullptr;
                s->ascBand = 0;
            }
            it = ascTg.erase (it);
        }
        else
            ++it;
    }
    for (auto& [id, c] : want)
    {
        auto& s = strip (id);
        if (mode != 0)
            s.setCrossover (f);
        auto& T = ascTg[id];
        if (T.depth == nullptr)
        {
            T.depth = std::make_unique<dsp::AutomatedParam> (0.0f);
            T.depth->prepare (sr, now);
            T.mode = mode;
        }
        T.depth->setTargetAtTime (static_cast<float> (model::ascDepth (a, c) * (mode == 0 ? s.base() : 1.0)), t, .02);
        ascMods[id].assign (quantum, 0.0f);
        s.ascMod = ascMods[id].data();
        s.ascBand = mode;
    }
    ascLive = ascOn && ! want.empty();
}

VocalChain* Mixer::vocalChain (const juce::String& id) noexcept
{
    auto it = vchains.find (id);
    return it == vchains.end() ? nullptr : it->second.get();
}

void Mixer::ascHit (double t, double v, bool fixed)
{
    if (! ascLive)
        return;
    const double lvl = fixed ? std::clamp (v, 0.0, 1.0) : ascVel ? std::pow (std::clamp (v, 0.0, 1.0), .7) : 1.0;
    t = std::max (t + ascOff, now);
    // a new dip crossfades from the last one; two at once: the newest wins
    if (! ascHits.empty())
    {
        auto& prev = ascHits.back();
        if (prev.t < t)
        {
            prev.fadeAt = std::min (prev.fadeAt, t);
            prev.stopAt = std::min (prev.stopAt, t + .004);
        }
        else
            prev.stopAt = std::min (prev.stopAt, t);
    }
    ascHits.push_back ({ t, lvl });
    if (ascHits.size() > 16)
        ascHits.erase (ascHits.begin());
}

bool Mixer::ascNowAt (double t, double& phase, double& lvl) const noexcept
{
    if (! ascLive)
        return false;
    for (auto it = ascHits.rbegin(); it != ascHits.rend(); ++it)
        if (it->t <= t)
        {
            phase = (t - it->t) / std::max (1e-6, ascLenSec);
            lvl = it->lvl;
            return phase < 1 && t < it->stopAt;
        }
    return false;
}

PluginFx* Mixer::findFx (const juce::String& strip, const juce::String& uid) const noexcept
{
    if (fxChains == nullptr)
        return nullptr;
    auto it = fxChains->find (strip);
    if (it == fxChains->end())
        return nullptr;
    for (auto& s : it->second.slots)
        if (s->uid == uid)
            return s.get();
    return nullptr;
}

void Mixer::setAscBypass (bool on)
{
    ascBypassed = on;
    ascBus.setTargetAtTime (static_cast<float> (ascOn && ! on ? ascAmt : 0), now, .008);
}

void Mixer::ascControl (int n) noexcept
{
    // the dips playing now, summed, times the depth of the whole sidechain
    std::fill (ascCtl, ascCtl + n, 0.0f);
    const double dt = 1 / sr, rate = 8000;
    const auto len = static_cast<double> (ascBuf.size());
    for (auto& h : ascHits)
        for (int i = 0; i < n; ++i)
        {
            const double t = now + i * dt;
            if (t < h.t || t >= h.stopAt)
                continue;
            const double x = (t - h.t) * rate;
            if (x >= len - 1)
                continue;
            const auto k = static_cast<size_t> (x);
            const double frac = x - static_cast<double> (k), c = ascBuf[k] * (1 - frac) + ascBuf[k + 1] * frac;
            double g = t < h.t + .003 ? h.lvl * (t - h.t) / .003 : h.lvl; // in over 3 ms
            if (t >= h.fadeAt)
                g *= std::max (0.0, 1 - (t - h.fadeAt) / .003); // out over 3 ms when the next one starts
            ascCtl[i] += static_cast<float> (c * g);
        }
    ascBus.process (ascScratch, n);
    for (int i = 0; i < n; ++i)
        ascCtl[i] *= ascScratch[i];
    float d[quantum];
    for (auto& [id, T] : ascTg)
    {
        T.depth->process (d, n);
        auto& m = ascMods[id];
        for (int i = 0; i < n; ++i)
            m[static_cast<size_t> (i)] = ascCtl[i] * d[i];
    }
    const double end = now + n * dt;
    ascHits.erase (std::remove_if (ascHits.begin(), ascHits.end(), [end, len, rate] (const AscHit& h) { return h.stopAt < end || h.t + len / rate < end - .01; }), ascHits.end());
}

void Mixer::processQuantum (float* const* out, int offset, int n) noexcept
{
    masterIn.clear (n);
    for (int i = 0; i < n; ++i)
    {
        masterIn.l[i] += clickIn[i];
        masterIn.r[i] += clickIn[i];
        clickIn[i] = 0;
    }
    revIn.clear (n);
    dlyIn.clear (n);
    if (! ascTg.empty())
        ascControl (n);
    {
        // the effects: each strip's chain, and how much each must wait for the most delayed one
        const FxChain* masterFx = nullptr;
        fxMax = 0;
        if (fxChains != nullptr)
            for (auto& [id, ch] : *fxChains)
                if (id != "master")
                    fxMax = std::max (fxMax, ch.latency());
        for (auto& [id, s] : strips)
        {
            const FxChain* c = nullptr;
            if (fxChains != nullptr)
                if (auto it = fxChains->find (id); it != fxChains->end())
                    c = &it->second;
            s->fx = c;
            s->comp = fxMax - (c != nullptr ? c->latency() : 0);
        }
        if (fxChains != nullptr)
            if (auto it = fxChains->find ("master"); it != fxChains->end())
                masterFx = &it->second;
        currentMasterFx = masterFx;
    }
    {
        const prof::Scope part (prof::strips);
        for (auto& [id, s] : strips)
            s->process (n, masterIn, revIn, dlyIn, song, sr);
    }
    std::optional<prof::Scope> part;
    part.emplace (prof::reverb);

    // reverb: revIn -> highpass 220 -> lowpass 6500 -> convolver -> gain .9 -> masterIn
    revHp.process (revIn.channels(), revIn.channels(), 2, n);
    revLp.process (revIn.channels(), revIn.channels(), 2, n);
    reverb.process (revIn.channels(), scratch.channels(), 2, n);
    masterIn.addFrom (scratch, n, .9f);

    part.emplace (prof::delay);
    // delay: dlyIn -> delay -> lowpass 3200 -> (x .38 back into the delay) and x .7 -> masterIn.
    // The delay is at least one quantum, so reading this block before writing it keeps the
    // feedback sample-exact (Chromium adds a 128-frame block per pass: not reproduced).
    delayLine.read (scratch.channels(), 2, n);
    delayLp.process (scratch.channels(), scratch.channels(), 2, n);
    for (int i = 0; i < n; ++i)
    {
        scratch2.l[i] = dlyIn.l[i] + scratch.l[i] * .38f;
        scratch2.r[i] = dlyIn.r[i] + scratch.r[i] * .38f;
    }
    delayLine.write (scratch2.channels(), 2, n);
    masterIn.addFrom (scratch, n, .7f);

    part.emplace (prof::master);
    // master: width matrix -> glue -> clip pre-gain -> clipper (4x) -> limiter -> master gain
    float ll[quantum], rl[quantum], lr[quantum], rr[quantum], g[quantum];
    LL.process (ll, n);
    RL.process (rl, n);
    LR.process (lr, n);
    RR.process (rr, n);
    for (int i = 0; i < n; ++i)
    {
        const float l = masterIn.l[i], r = masterIn.r[i];
        scratch.l[i] = ll[i] * l + rl[i] * r;
        scratch.r[i] = lr[i] * l + rr[i] * r;
    }
    // the master's VST3 effects, before Beatbench's own glue, clipper and limiter
    if (currentMasterFx != nullptr)
        currentMasterFx->process (scratch.l, scratch.r, n, song, sr, fxMax); // (the strips' effects came first)
    if (! bypassDynamics)
        glue.process (scratch.channels(), scratch.channels(), 2, n);
    cpre.process (g, n);
    for (int i = 0; i < n; ++i)
    {
        scratch.l[i] *= g[i];
        scratch.r[i] *= g[i];
    }
    clipper.process (scratch.channels(), scratch.channels(), 2, n);
    master.process (g, n);
    if (finishOn && ! rawMaster)
    {
        // (a master volume above 1 goes in before the finish, so nothing gets over its ceiling)
        for (int i = 0; i < n; ++i)
        {
            const float up = std::max (1.0f, g[i]);
            scratch.l[i] *= up;
            scratch.r[i] *= up;
            g[i] = std::min (1.0f, g[i]);
        }
        finish.process (scratch.l, scratch.r, n);
    }
    else if (! bypassDynamics && ! rawMaster)
        limiter.process (scratch.channels(), scratch.channels(), 2, n);
    for (int i = 0; i < n; ++i)
    {
        out[0][offset + i] = scratch.l[i] * g[i];
        out[1][offset + i] = scratch.r[i] * g[i];
    }

    samplesDone += n;
    now = startSeconds + static_cast<double> (samplesDone) / sr;
}
} // namespace bb::engine
