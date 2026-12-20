#pragma once

// Phase 0 smoke-test oscillator: a plain sine added to every output channel.
// Real-time safe: no allocation, no locks.

namespace bb
{
class TestTone
{
public:
    static constexpr double defaultFrequency = 440.0;
    static constexpr float defaultLevel = 0.25118864f; // -12 dBFS

    void prepare (double sampleRate) noexcept;
    void reset() noexcept { phase = 0.0; }

    void setFrequency (double hz) noexcept { frequency = hz; }
    void setLevel (float linearGain) noexcept { level = linearGain; }

    double getFrequency() const noexcept { return frequency; }
    float getLevel() const noexcept { return level; }

    // Adds the tone to channels [0, numChannels) of `out`, numSamples each.
    void addTo (float* const* out, int numChannels, int numSamples) noexcept;

private:
    double sampleRate = 48000.0;
    double frequency = defaultFrequency;
    double phase = 0.0; // 0..1
    float level = defaultLevel;
};
} // namespace bb
