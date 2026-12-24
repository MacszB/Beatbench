#pragma once

#include "dsp/Convolver.h"

#include <array>
#include <vector>

namespace bb::dsp
{
// How loud something is, as streaming services measure it (ITU-R BS.1770: K-weighted, gated, in LUFS), its true peak
// (between the samples too), how its sound is spread from bass to treble, and how wide it is. Fed in blocks.
class LoudnessMeter
{
public:
    static constexpr int bandCount = 10; // octaves around 31, 63, 125 ... 16000 Hz
    explicit LoudnessMeter (double sampleRate, bool truePeaks = true);
    void add (const float* left, const float* right, int n);

    double integrated() const;       // LUFS of the parts that play; -100: silence
    double loudest (double seconds = 3) const; // the loudest stretch of that length
    double truePeakDb() const;       // dBTP
    double playing() const;          // share of the time it is heard, 0 .. 1
    std::array<double, bandCount> bands() const; // dB, each octave's share of the power (all together 0 dB)
    double sideShare() const;        // power of left minus right against all of it: 0 mono, .5 unrelated sides
    double seconds() const { return static_cast<double> (total) / sr; }

private:
    void spectrum();
    struct K
    {
        double b[2][3] {}, a[2][2] {}, z[2][2][2] {}; // two filters: stage, channel, memory
    } k;
    double sr;
    bool peaks;
    long long total = 0;
    std::vector<double> parts; // K-weighted power in each 100 ms
    double sum = 0, mid = 0, side = 0;
    int inPart = 0, partLength;
    float top = 0;
    std::array<std::vector<float>, 4> phases; // the 4x interpolator
    std::array<std::array<float, 64>, 2> past {};
    int pastAt = 0;
    Fft fft { 4096 };
    std::vector<float> window, frame;
    std::vector<std::complex<double>> work;
    int inFrame = 0;
    std::array<double, bandCount> power {};
};
} // namespace bb::dsp
