#include "dsp/BufferSource.h"

#include "dsp/Biquad.h" // quantum

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
void BufferSource::prepare (double sampleRate, double startAt) noexcept
{
    sr = sampleRate;
    timeOrigin = startAt;
    samplesDone = 0;
    playbackRate.prepare (sampleRate, startAt);
    detune.prepare (sampleRate, startAt);
}

void BufferSource::start (double when, double offsetSeconds, double durationSeconds) noexcept
{
    startTime = when;
    offset = std::max (0.0, offsetSeconds);
    duration = durationSeconds;
    started = false;
    done = false;
}

void BufferSource::process (float* const* out, int numChannels, int numSamples) noexcept
{
    for (int quantumStart = 0; quantumStart < numSamples; quantumStart += quantum)
    {
        const int n = std::min (quantum, numSamples - quantumStart);
        // k-rate: one rate per quantum
        const double rate = playbackRate.processKRate (n) * std::pow (2.0, (detune.processKRate (n) + liveBendCents) / 1200.0);
        const int length = buffer != nullptr ? buffer->length() : 0;
        const double step = length > 0 ? rate * buffer->sampleRate / sr : 0.0;

        for (int i = 0; i < n; ++i)
        {
            const int k = quantumStart + i;
            const double t = timeOrigin + static_cast<double> (samplesDone + k) / sr;
            bool playing = ! done && length > 0 && t >= startTime && t < stopTime;
            if (playing && ! started)
            {
                started = true;
                // Chromium: the offset is rounded to a whole frame (TimeToSampleFrame), and a
                // start between two frames is sub-sample accurate: the first frame reads
                // (frame time - start time) further in, interpolated.
                position = std::round (offset * buffer->sampleRate) + (t - startTime) * rate * buffer->sampleRate;
                endFrame = length;
                if (duration >= 0 && ! loop)
                    endFrame = std::min<double> (length, position + duration * buffer->sampleRate);
            }

            double loopA = 0, loopB = length;
            if (loop && loopStart >= 0 && loopStart < loopEnd)
            {
                loopA = std::min<double> (loopStart * buffer->sampleRate, length);
                loopB = std::min<double> (loopEnd * buffer->sampleRate, length);
            }
            if (playing && loop && position >= loopB && loopB > loopA)
                position = loopA + std::fmod (position - loopA, loopB - loopA);
            if (playing && ! loop && (position >= endFrame || position < 0))
            {
                done = true;
                playing = false;
            }
            if (t >= stopTime)
                done = started || done;

            if (! playing)
            {
                for (int ch = 0; ch < numChannels; ++ch)
                    out[ch][k] = 0.0f;
                continue;
            }

            const int i0 = static_cast<int> (position);
            int i1 = i0 + 1;
            if (i1 >= (loop ? static_cast<int> (loopB) : length))
                i1 = loop ? static_cast<int> (loopA) : i0;
            const auto frac = static_cast<float> (position - i0);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto& data = buffer->channels[static_cast<size_t> (std::min (ch, static_cast<int> (buffer->channels.size()) - 1))];
                const float a = data[static_cast<size_t> (i0)], b = data[static_cast<size_t> (i1)];
                out[ch][k] = a + (b - a) * frac;
            }
            position += step;
        }
    }
    samplesDone += numSamples;
}
} // namespace bb::dsp
