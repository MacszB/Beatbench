#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <memory>
#include <vector>

// One equation of the graph, as people write them: "7 sin(pi x / 2) {frac(2x) < .8}", "-12 + 38e^(-9{x})",
// "pick(4x, 0, 3, 7, 12)". It is read once and worked out for many x at a time. No value (NaN) is a gap in the curve.
//   x         beats from the start of the loop       t     seconds
//   {x}       the part after the point (frac)        |x|   without its sign
//   ... {c}   only where c is true                   {c: a, d: b, e}  a where c, b where d, e otherwise
//   y1, y2    the lines above                        a b c d          the sliders
namespace bb::graph
{
class Formula
{
public:
    static constexpr int block = 128;
    struct Inputs
    {
        const double* x = nullptr; // beats, `block` of them at most
        double secondsPerBeat = .5;
        std::array<double, 4> sliders { 1, 1, 1, 1 };
        const std::vector<std::vector<double>>* lines = nullptr; // what the lines above gave for these x
    };
    Formula() = default;
    // line: which line of the graph it is, from 0 (it may use the ones before it)
    Formula (const juce::String& text, int line);

    const juce::String& problem() const noexcept { return wrong; } // in plain words; empty: it reads well
    bool empty() const noexcept { return code.empty(); }
    bool usesSlider (int i) const;
    std::vector<int> usesLines() const;
    void run (const Inputs& in, int n, double* out) const;

    // for the help: a name, how it is written and what it gives
    struct Help { const char* write; const char* gives; };
    static const std::vector<Help>& help();

    struct Step
    {
        int op = 0, arg = 0;
        double value = 0;
    };

private:
    std::vector<Step> code; // (a stack machine's, in order)
    int depth = 0;
    juce::String wrong;
};
} // namespace bb::graph
