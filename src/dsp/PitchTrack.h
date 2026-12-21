#pragma once

#include <cmath>
#include <vector>

// vdsp.js V.analyze: YIN pitch tracking at 16 kHz, every 10 ms: f0 (Hz, 0 = unvoiced), confidence
// and loudness, with the same clean-up (quiet or unsure frames unvoiced, octave slips and blips fixed,
// tiny gaps bridged).
namespace bb::dsp
{
struct PitchTrack
{
    double hop = .01;
    std::vector<float> f0, conf, rms;
};
PitchTrack analyzePitch (const std::vector<float>& x, double sampleRate);
inline double hzToMidi (double f) { return 69 + 12 * std::log2 (f / 440); }
} // namespace bb::dsp
