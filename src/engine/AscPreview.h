#pragma once

#include "dsp/Biquad.h"
#include "engine/VoiceGraph.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <vector>

// The sidechain's Preview (audio.js ascPreview / scpTick / scpKick / scpHit): a kick on every beat
// and a held chord (ten detuned saws, lowpassed), the chord ducked by the current sidechain settings:
// the curve, its length, depth, timing, band (whole sound, lows or highs) and split, and the rhythm
// grid when that is the trigger. Without the song: the live player plays it while stopped. Follows
// the settings as they change. Render thread.
namespace bb::engine
{
class AscPreview
{
public:
    void prepare (double sampleRate) { sr = sampleRate; }
    void start (double now);
    void stop (double now) noexcept { stopping = true; juce::ignoreUnused (now); }
    bool active() const noexcept { return running; } // still sounding (fading out after stop)
    bool stopped() const noexcept { return stopping || ! running; }

    // n samples from `now` added into mono (it goes into the master bus); S is the project
    void render (float* out, int n, double now, const juce::var& S, bool bypassed);

    // where the dip is (for the curve's playhead): phase 0..1 of the latest dip and its level, or false
    bool current (double t, double& phase, double& lvl) const noexcept;
    int stepAt (double t) const noexcept; // the 16th step sounding at t, or -1

private:
    void schedule (double until, const juce::var& a, double stepSeconds, double lenSeconds);
    void hit (double t, double lvl, double offset, double lenSeconds);

    double sr = 48000, clock = 0; // clock: the start of the quantum being rendered
    bool running = false, stopping = false;
    double outGain = 0;
    std::unique_ptr<VoiceGraph> pad;
    std::vector<std::unique_ptr<VoiceGraph>> kicks;
    dsp::Biquad split[4]; // lowpass, lowpass, highpass, highpass at the crossover
    double splitFreq = 0;
    double bus = 0, wF = 1, wL = 0, wH = 0; // smoothed depth and band weights

    struct Hit { double t, lvl, len, fadeAt = 1e300, stopAt = 1e300; };
    std::vector<Hit> hits;
    std::vector<float> buf; // the curve - 1 at 8 kHz, then a 12 ms glide back up
    juce::String bufKey;
    double bufLen = 0;      // seconds of curve in buf

    long long step = 0;
    double nextT = 0;
    struct Past { long long i; double t; };
    std::vector<Past> past;
};
} // namespace bb::engine
