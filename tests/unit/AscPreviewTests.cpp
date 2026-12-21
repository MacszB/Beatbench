#include "engine/AscPreview.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace js = bb::js;

namespace
{
// the preview rendered for 2 s at 120 BPM with a sidechain depth; returns the mono output
std::vector<float> renderPreview (double amt, const char* band)
{
    auto S = bb::model::demo();
    js::set (S, "bpm", 120.0);
    bb::model::ascEnsure (S);
    auto a = js::get (S, "asc");
    js::set (a, "amt", amt);
    js::set (a, "band", band);
    js::set (a, "src", "auto");
    // a dip that stays fully down for most of 3 steps (375 ms at 120 BPM), then comes back up
    js::set (a, "len", 3.0);
    js::set (a, "curve", juce::Array<juce::var> { juce::Array<juce::var> { 0.0, 0.0, 0.0 }, juce::Array<juce::var> { .9, 0.0, 0.0 }, juce::Array<juce::var> { 1.0, 1.0, 0.0 } });
    const double sr = 48000;
    bb::engine::AscPreview p;
    p.prepare (sr);
    p.start (0);
    std::vector<float> out (static_cast<size_t> (sr * 2), 0.0f);
    for (size_t pos = 0; pos + bb::dsp::quantum <= out.size(); pos += bb::dsp::quantum)
        p.render (out.data() + pos, bb::dsp::quantum, static_cast<double> (pos) / sr, S, false);
    return out;
}
double rms (const std::vector<float>& x, double from, double to)
{
    double e = 0;
    const auto a = static_cast<size_t> (from * 48000), b = static_cast<size_t> (to * 48000);
    for (auto i = a; i < b; ++i)
        e += x[i] * static_cast<double> (x[i]);
    return std::sqrt (e / static_cast<double> (b - a));
}
} // namespace

TEST_CASE ("Sidechain preview: the chord ducks after each kick", "[sidechain]")
{
    const auto none = renderPreview (0, "full"), full = renderPreview (1, "full");
    // beats at .06 + k * .5 s; 250 ms in, the kick has died away and the dip is still fully down;
    // by 440 ms the dip is over
    double ducked = 0, open = 0;
    for (int k = 1; k < 3; ++k)
    {
        const double beat = .06 + k * .5;
        ducked += rms (full, beat + .25, beat + .3) / std::max (1e-9, rms (none, beat + .25, beat + .3));
        open += rms (full, beat + .44, beat + .49) / std::max (1e-9, rms (none, beat + .44, beat + .49));
    }
    INFO ("ducked " << ducked / 2 << ", open " << open / 2);
    CHECK (ducked / 2 < .1); // the chord is gone while the dip is down
    CHECK (open / 2 > .95);   // back up before the next kick
    CHECK (open / 2 < 1.05);

    // the playhead: a dip is under way just after a beat
    bb::engine::AscPreview p;
    p.prepare (48000);
    auto S = bb::model::demo();
    bb::model::ascEnsure (S);
    p.start (0);
    std::vector<float> out (bb::dsp::quantum);
    double t = 0;
    for (; t < .1; t += bb::dsp::quantum / 48000.0)
        p.render (out.data(), bb::dsp::quantum, t, S, false);
    double ph = 0, lv = 0;
    CHECK (p.current (t, ph, lv));
    CHECK (ph > 0);
    CHECK (ph < 1);
    CHECK (p.stepAt (t) == 0);
    // stopping fades it out and ends it
    p.stop (t);
    for (int i = 0; i < 200 && p.active(); ++i, t += bb::dsp::quantum / 48000.0)
        p.render (out.data(), bb::dsp::quantum, t, S, false);
    CHECK_FALSE (p.active());
}
