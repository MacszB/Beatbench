#pragma once

#include <cstdint>

namespace bb::dsp
{
// The engine's Math.random: mulberry32, written so the same seed gives the same numbers
// in C++ and in JavaScript. The golden checks replace Math.random in the browser with
// this generator, so renders with random parts (the reverb impulse, noise, noise start
// offsets) can be compared sample for sample. In JavaScript:
//   a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a);
//   t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296;
class JsRandom
{
public:
    explicit JsRandom (std::uint32_t seed = 1) noexcept : state (seed) {}

    double next() noexcept // [0, 1)
    {
        state += 0x6D2B79F5u;
        std::uint32_t t = (state ^ (state >> 15)) * (1u | state);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return static_cast<double> (t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t state;
};
} // namespace bb::dsp
