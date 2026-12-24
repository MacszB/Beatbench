#pragma once

#include "dsp/Biquad.h"
#include "dsp/Primitives.h"

#include <array>
#include <vector>

namespace bb::dsp
{
// The last step of a finished song: a gentle four-band EQ, the deep bass in the middle, then as loud as asked without
// going over the ceiling: a soft clipper takes the tips off the hardest hits and a look-ahead limiter does the rest.
class MasterStage
{
public:
    struct Settings
    {
        std::array<double, 4> eq {}; // dB: low shelf 90 Hz, bell 300 Hz, bell 3 kHz, high shelf 9 kHz
        double gain = 0;             // dB
        double ceiling = -1;         // dBTP
        bool operator== (const Settings&) const = default;
    };
    void prepare (double sampleRate);
    void set (const Settings& s, double time = 0, bool glide = false);
    const Settings& settings() const noexcept { return now; }
    void reset();
    void process (float* left, float* right, int n) noexcept; // n up to a quantum
    int latency() const noexcept;                             // samples
    float reductionDb() const noexcept { return shownDb; }    // what the limiter takes off now (<= 0)

private:
    double sr = 48000;
    Settings now;
    std::array<Biquad, 4> filters;
    Biquad sideLow;
    AutomatedParam gain { 1.0f };
    WaveShaper clip;
    // the limiter
    int ahead = 64, at = 0;
    float ceil = .891f, held = 1, slow = 1, release = 0, slowIn = 0, slowOut = 0, shownDb = 0;
    std::array<std::vector<float>, 2> line;
    std::vector<float> need, box; // the gain each sample needs, and the last ones for the smoothing
    double boxSum = 0;
    std::vector<std::pair<long long, float>> low; // the smallest within reach (a ring)
    size_t lowFrom = 0, lowCount = 0;
    long long count = 0;
    std::array<std::array<float, 16>, 2> past {};
    std::array<std::array<float, 12>, 3> between {}; // three points between two samples
};
} // namespace bb::dsp
