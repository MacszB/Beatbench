#pragma once

#include "dsp/AutomatedParam.h"

#include <memory>
#include <vector>

namespace bb::dsp
{
// Audio data shared between voices (an AudioBuffer): channels of samples and their rate.
struct AudioData
{
    std::vector<std::vector<float>> channels;
    double sampleRate = 48000.0;
    int length() const noexcept { return channels.empty() ? 0 : static_cast<int> (channels[0].size()); }
};

// Web Audio AudioBufferSourceNode: start (when, offset, duration), stop, k-rate
// playbackRate and detune (computed rate = playbackRate * 2^(detune/1200), scaled by the
// buffer's rate over the context's), optional loop between loopStart and loopEnd, linear
// interpolation between samples.
class BufferSource
{
public:
    BufferSource() noexcept : playbackRate (1.0f), detune (0.0f) {}

    void prepare (double sampleRate, double startTime = 0.0) noexcept;
    void setBuffer (std::shared_ptr<const AudioData> data) noexcept { buffer = std::move (data); }
    void start (double when, double offsetSeconds = 0.0, double durationSeconds = -1.0) noexcept;
    void stop (double when) noexcept { stopTime = when; }
    bool finished() const noexcept { return done; }

    bool loop = false;
    double loopStart = 0.0, loopEnd = 0.0; // seconds; the whole buffer when not loopStart < loopEnd

    AutomatedParam playbackRate;
    AutomatedParam detune;
    float liveBendCents = 0; // a held key's pitch bend (live MIDI), on top of detune

    // Writes numChannels channels (missing buffer channels repeat the last one; zeros
    // outside the playing time).
    void process (float* const* out, int numChannels, int numSamples) noexcept;

private:
    std::shared_ptr<const AudioData> buffer;
    double sr = 48000.0, timeOrigin = 0.0;
    long long samplesDone = 0;
    double startTime = std::numeric_limits<double>::infinity(), stopTime = std::numeric_limits<double>::infinity();
    double offset = 0.0, duration = -1.0, position = 0.0, endFrame = 0.0;
    bool started = false, done = false;
};
} // namespace bb::dsp
