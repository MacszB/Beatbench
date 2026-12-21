#pragma once

#include <vector>

// A feedback howl while recording: the mic hears the speakers (or an audio interface's direct monitor)
// that play what the mic hears, and one frequency rings louder and louder. howl() looks at the latest
// input: the strongest peak above 1 kHz, how far it stands out from the rest of the spectrum, and the
// level. FeedbackWatch says "feedback" when that lasts (a sung note moves and has overtones; a howl
// holds one pure frequency).
namespace bb::vocals
{
struct Howl
{
    double freq = 0, tonality = 0, rms = 0; // tonality: the peak over the spectrum's median
};
Howl howl (const float* x, int n, double sampleRate); // n: a power of two (2048 or 4096 are good)

class FeedbackWatch
{
public:
    // called a few times a second with the newest input; true once a howl has lasted about 0.6 s
    bool update (const Howl& h, double secondsSinceLast);
    void reset() { held = 0; lastFreq = 0; }
    double frequency() const { return lastFreq; }

private:
    double held = 0, lastFreq = 0;
};
} // namespace bb::vocals
