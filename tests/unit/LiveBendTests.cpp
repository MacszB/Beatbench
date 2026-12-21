#include "dsp/PitchTrack.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <cmath>

namespace js = bb::js;

namespace
{
// the median pitch (MIDI note) of the voiced frames
double medianNote (const std::vector<float>& x, double sr)
{
    const auto pt = bb::dsp::analyzePitch (x, sr);
    std::vector<double> m;
    for (size_t i = 0; i < pt.f0.size(); ++i)
        if (pt.f0[i] > 0)
            m.push_back (bb::dsp::hzToMidi (pt.f0[i]));
    if (m.empty())
        return 0;
    std::nth_element (m.begin(), m.begin() + static_cast<std::ptrdiff_t> (m.size() / 2), m.end());
    return m[m.size() / 2];
}
} // namespace

TEST_CASE ("Live MIDI: the pitch wheel bends a held note", "[engine][livemidi]")
{
    const auto S = bb::model::demo();
    const auto& sounds = bb::model::SoundCatalog::builtIn();
    // a single-note synth channel of the demo (a lead or bass, not a chord sound)
    juce::var ch;
    for (auto cat : { "Leads", "Plucks", "Bass" })
        for (auto& c : *js::get (S, "channels").getArray())
            if (const auto* s = sounds.find (js::get (c, "type").toString()); ! js::truthy (ch) && s != nullptr && s->kind == "synth" && s->cat == cat)
                ch = c;
    REQUIRE (js::truthy (ch));

    const double sr = 48000;
    bb::engine::VoiceContext cx;
    cx.sampleRate = sr;
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = bb::engine::VoiceContext::makeNoise (sr, cx.random);
    mixer.sync (S, 0, true);
    bb::engine::VoiceMixer voices (mixer, cx, sounds);
    voices.setProject (S);

    // render `seconds` of the live note into x, starting at sample `at`
    std::vector<float> l (static_cast<size_t> (sr * 1.2)), r (l.size());
    int pos = 0;
    const auto render = [&] (double seconds)
    {
        const int end = pos + static_cast<int> (sr * seconds);
        float* out[] = { l.data(), r.data() };
        for (; pos < end; pos += bb::dsp::quantum)
            voices.renderQuantum (out, pos, bb::dsp::quantum);
    };
    voices.liveOn (ch, 69, .8, 7, 0.0); // A4
    render (.4);
    voices.liveBend (7, 200); // the wheel up, a 2-semitone range: a whole tone
    render (.4);
    voices.liveBend (7, 0);   // back to the centre
    render (.4);

    const auto part = [&] (double from, double to)
    {
        return std::vector<float> (l.begin() + static_cast<std::ptrdiff_t> (sr * from), l.begin() + static_cast<std::ptrdiff_t> (sr * to));
    };
    const double before = medianNote (part (.1, .4), sr), bent = medianNote (part (.5, .8), sr), after = medianNote (part (.9, 1.2), sr);
    double e = 0;
    for (auto v : l)
        e += v * (double) v;
    INFO (js::get (ch, "name").toString() << " (" << js::get (ch, "type").toString() << "), rms " << std::sqrt (e / l.size()));
    INFO ("before " << before << ", bent " << bent << ", after " << after);
    REQUIRE (before > 0);
    // octave errors in the tracker aside, the bend is a whole tone up and back
    const double up = std::fmod (bent - before + 120, 12.0);
    CHECK (up == Catch::Approx (2.0).margin (.15));
    CHECK (std::fmod (after - before + 120.5, 12.0) - .5 == Catch::Approx (0.0).margin (.15));
    // a key it doesn't hold changes nothing
    voices.liveBend (99, 500);
}
