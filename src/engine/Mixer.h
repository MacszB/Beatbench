#pragma once

#include "engine/PluginFx.h"
#include "dsp/Biquad.h"
#include "dsp/Compressor.h"
#include "engine/VocalChain.h"
#include "dsp/Convolver.h"
#include "dsp/JsRandom.h"
#include "dsp/Loudness.h"
#include "dsp/MasterStage.h"
#include "dsp/Primitives.h"
#include "engine/Scheduler.h"

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <vector>

// The web app's mixer graph (audio.js `build`, `strip`, `setDrive`, `syncE`), built from
// bb_dsp's Web Audio primitives and wired exactly as the JavaScript wires its nodes.
namespace bb::engine
{
constexpr int quantum = dsp::quantum;

// A stereo block of one quantum.
struct StereoBlock
{
    float l[quantum] {}, r[quantum] {};
    float* ptrs[2] { l, r };
    float* const* channels() noexcept { return ptrs; }
    void clear (int n) noexcept
    {
        std::fill (l, l + n, 0.0f);
        std::fill (r, r + n, 0.0f);
    }
    void addFrom (const StereoBlock& b, int n, float gain = 1.0f) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            l[i] += b.l[i] * gain;
            r[i] += b.r[i] * gain;
        }
    }
};

// One channel strip (audio.js `strip`):
// in -> low shelf 180 Hz -> peaking 1100 Hz (Q .8) -> high shelf 5200 Hz -> drive
// (WaveShaper 2x) -> duck gain (dk) -> forced stereo -> right side delayed by up to
// 50 ms (width) -> StereoPanner -> out gain -> master; out -> reverb send (rs) and
// delay send (ds).
class Strip
{
public:
    Strip (double sampleRate, double now);

    // Voices add into this block (mono voices write the same signal to both sides, as
    // the strip's forced-stereo stage would copy it).
    StereoBlock input;
    // metering (render thread): the output's peaks since they were last taken, the last quantum (mid)
    float peakL = 0, peakR = 0;
    float lastOut[dsp::quantum] {};
    dsp::LoudnessMeter* probe = nullptr; // measures the output while a render balances the channels

    dsp::Biquad lo, mid, hi;
    dsp::WaveShaper drive;
    dsp::AutomatedParam dk;   // duck / drive compensation gain
    dsp::Delay hz { 0.05 };   // width: the right side's delay
    dsp::StereoPanner pan;
    dsp::AutomatedParam out, rs, ds;

    // The automatic sidechain this quantum (set by the mixer): added to dk (full), or to the low or
    // high band's gain after a Linkwitz-Riley split (audio.js band()). Null when it is not a target.
    const float* ascMod = nullptr;
    int ascBand = 0; // 0 full, 1 low, 2 high
    void setCrossover (double f);

    // audio.js setDrive: the curve (none below 0.01) and the compensation `base`.
    void setDrive (double d);
    double base() const noexcept { return driveBase; }

    // VST3 effects after the EQ (set by the mixer each quantum), then a delay that lines this strip up
    // with the one whose effects delay it most (latency compensation)
    const FxChain* fx = nullptr;
    int comp = 0;

    // Processes one quantum (n <= 128) of `input` (then clears it) and adds to the buses.
    void process (int n, StereoBlock& master, StereoBlock& reverb, StereoBlock& delay, const SongTime& song = {}, double sampleRate = 48000) noexcept;

private:
    double driveValue = -1.0, driveBase = 1.0;
    dsp::Biquad bf[4]; // lowpass, lowpass, highpass, highpass
    double xover = 0;
    float bandL[2][quantum] {}, bandH[2][quantum] {};
    std::map<int, std::vector<float>> curveCache; // driveCurve's cache, keyed by round(d * 200)
    std::vector<float> compL, compR; // the compensation delay's ring (made on first use)
    int compPos = 0;
};

class Mixer
{
public:
    // Builds the shared buses; the reverb impulse takes its noise from `random` (audio.js
    // impulse() with Math.random). Not real-time safe.
    void prepare (double sampleRate, double startTime, dsp::JsRandom& random);
    void prepare (double sampleRate, double startTime = 0.0, unsigned seed = 1)
    {
        dsp::JsRandom random (seed);
        prepare (sampleRate, startTime, random);
    }

    double sampleRate() const noexcept { return sr; }
    double time() const noexcept { return now; }
    // silence while idle: only the clock moves on (the effects' states are silent already)
    void skip (int n) noexcept
    {
        samplesDone += n;
        now = startSeconds + static_cast<double> (samplesDone) / sr;
    }

    // The strip for a channel id, created on first use (audio.js `strip`; allocates).
    Strip& strip (const juce::String& channelId);
    Strip* findStrip (const juce::String& channelId) noexcept;
    // for a voice: its channel may be deleted while it still sounds, and the strip stays until the last voice let go
    std::shared_ptr<Strip> hold (const juce::String& channelId) { strip (channelId); return strips[channelId]; }
    template <typename F>
    void forEachStrip (F&& f)
    {
        for (auto& [id, s] : strips)
            f (id, *s);
    }

    // audio.js syncE: sets every strip and master parameter from the project at time t,
    // with the same time constants. Creates and removes strips (not real-time safe yet).
    void sync (const juce::var& project, double t, bool isPlaying);

    // The scheduler's parameter calls (applyAuto) and ducks (audio.js env, 'manual' shape).
    void setParam (const juce::String& channelId, ScheduleTarget::Param which, double value, double t, double timeConstant);
    void setDrive (const juce::String& channelId, double drive);
    void duck (const juce::String& channelId, double t, double amount, double release);
    // the automatic sidechain (audio.js ascSync / ascHit)
    void ascHit (double t, double v, bool fixed);
    void setAscBypass (bool on); // held bypass: hear the mix without it
    // VST3 effects (Phase 9): the strips' and the master's chains. Render thread (the live player hands
    // over the app's map); the snapshot is kept until the next one.
    void setFx (std::shared_ptr<const FxChains> chains) { fxChains = std::move (chains); }
    SongTime song; // where the song is at the start of the next block: whoever runs the mixer says so (for the plug-ins)
    int fxLatency() const noexcept { return fxMax; } // the most any strip's effects delay it
    PluginFx* findFx (const juce::String& strip, const juce::String& uid) const noexcept; // strip: a channel id or "master"
    // the latest dip at time t (not after it ended): its phase 0..1 and level; false when none
    bool ascNowAt (double t, double& phase, double& lvl) const noexcept;
    // a vocal track's live chain (audio.js vchain), made in sync; null for other channels
    VocalChain* vocalChain (const juce::String& channelId) noexcept;
    bool vocalBypass = false; // Hold for original

    // Renders numSamples into out[0], out[1] (replacing). Whole quanta keep the reverb
    // latency-free; process in multiples of 128.
    void process (float* const* out, int numSamples) noexcept;
    // added straight into the master bus by the next quantum (the metronome), then cleared
    float* clickInput() noexcept { return clickIn; }

    // Master section parameters (audio.js build), for automation.
    dsp::AutomatedParam LL, RL, LR, RR; // width matrix
    dsp::AutomatedParam cpre, master;
    dsp::Delay delayLine { 2.0 };

    // Diagnostics: leave the glue compressor and the limiter out.
    bool bypassDynamics = false;
    // the last step of a finished song (the project's "finish"), in place of the plain limiter
    bool finishing() const noexcept { return finishOn; }
    int finishLatency() const noexcept { return finishOn && ! rawMaster ? finish.latency() : 0; }
    float finishReductionDb() const noexcept { return finishOn ? finish.reductionDb() : 0.0f; }
    bool rawMaster = false; // a render to work out the finish: neither it nor the limiter

private:
    void processQuantum (float* const* out, int offset, int n) noexcept;

    double sr = 48000.0, now = 0.0, startSeconds = 0.0;
    long long samplesDone = 0;
    std::map<juce::String, std::shared_ptr<Strip>> strips;

    StereoBlock masterIn, revIn, dlyIn, scratch, scratch2;
    float clickIn[dsp::quantum] {};
    dsp::Biquad revHp, revLp, delayLp;
    dsp::Convolver reverb;
    dsp::Compressor glue, limiter;
    dsp::WaveShaper clipper;
    dsp::MasterStage finish;
    bool finishOn = false;
    juce::String clipMode;

    void ascSync (const juce::var& S, double t);
    void ascControl (int n) noexcept;
    struct AscHit { double t, lvl, fadeAt = 1e300, stopAt = 1e300; };
    bool ascOn = false, ascLive = false, ascVel = false, ascBypassed = false;
    double ascOff = 0, ascAmt = .6, ascLenSec = .25;
    int ascMode = 0;
    std::vector<float> ascBuf; // the curve - 1 at 8 kHz, then a short glide back to 0
    juce::String ascKey;
    dsp::AutomatedParam ascBus { 0.0f };
    struct AscTarget { std::unique_ptr<dsp::AutomatedParam> depth; int mode = 0; };
    std::map<juce::String, AscTarget> ascTg;
    std::vector<AscHit> ascHits;
    float ascCtl[quantum] {}, ascScratch[quantum] {};
    std::map<juce::String, std::vector<float>> ascMods;
    std::map<juce::String, std::unique_ptr<VocalChain>> vchains;
    std::shared_ptr<const FxChains> fxChains;
    int fxMax = 0;
    const FxChain* currentMasterFx = nullptr;
};

// The curves audio.js builds (driveCurve, clipCurve).
std::vector<float> driveCurve (double d);
std::vector<float> clipCurve (const juce::String& mode);
// impulse(ac, sec): stereo noise decaying as (1 - i/n)^2.6 with a 12 ms fade-in.
std::vector<std::vector<float>> reverbImpulse (double sampleRate, double seconds, dsp::JsRandom& random);
} // namespace bb::engine
