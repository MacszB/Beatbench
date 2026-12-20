#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// The golden check's measurements (plan: "5 ms loudness within 1.5 dB, centroid 10%,
// tail 5%"), the same code for browser and native renders.
namespace bb::io
{
struct SoundMetrics
{
    double peakDb = -200;           // sample peak, dBFS
    std::vector<double> envelopeDb; // RMS in 5 ms windows, dBFS (floored at -200)
    double centroidHz = 0;          // spectral centroid of the whole sound
    double tailSeconds = 0;         // end of the last 5 ms window within 60 dB of the loudest
    double sampleRate = 44100;
    int runs = 1;                   // renders averaged into these numbers

    juce::var toVar() const;
    static SoundMetrics fromVar (const juce::var& v);
};

SoundMetrics analyse (const float* samples, int numSamples, double sampleRate);

// Several renders of a sound with random parts (noise): envelope averaged as power,
// centroid and tail as means, peak as the loudest.
SoundMetrics average (const std::vector<SoundMetrics>& renders);

struct Comparison
{
    bool ok = true;
    double worstEnvelopeDb = 0; // the largest loudness difference among windows that count
    int worstWindow = -1;
    double centroidError = 0;   // relative
    double tailError = 0;       // relative
    double energyDiffDb = 0;    // whole-sound energy, native minus reference
    double windowsWithin = 1;   // share of counted windows within the envelope tolerance
    juce::String summary() const;
};

// Envelope windows count while the reference is within 40 dB of its loudest window.
Comparison compare (const SoundMetrics& native, const SoundMetrics& reference,
                    double envelopeToleranceDb = 1.5, double centroidTolerance = .10, double tailTolerance = .05);
} // namespace bb::io
