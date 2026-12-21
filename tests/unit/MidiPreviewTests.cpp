#include "midi/MidiFile.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

TEST_CASE ("MIDI import: Listen hears a part's first four bars as it would import", "[midi]")
{
    // a bass line in bar 3 onwards (two empty bars first), 8 quarter notes, and a drum part
    bb::midi::File m;
    m.ppq = 96;
    m.tempo = 120.0;
    for (int i = 0; i < 24; ++i)
        m.notes.push_back ({ 32 * 96.0 / 4 + i * 96.0, 32 * 96.0 / 4 + i * 96.0 + 80, 36 + (i % 4) * 3, 100, 0, 0, 0, false, 0, 0 });
    for (int i = 0; i < 8; ++i)
        m.notes.push_back ({ i * 48.0, i * 48.0 + 20, i % 2 == 0 ? 36 : 38, 110, 9, 1, 0, false, 0, 0 });
    m.lenT = 32 * 96.0 / 4 + 24 * 96.0;
    const auto S = bb::model::demo();
    auto parts = bb::midi::partsOf (m, 120);
    REQUIRE (parts.size() == 2);
    for (auto& pt : parts)
    {
        pt.dest = bb::midi::guess (pt); // as the import window does when it opens
        const auto v = bb::midi::voicesOf (pt, m, S);
        REQUIRE_FALSE (v.voices.empty());
        CHECK (v.sec == Catch::Approx (.125));
        CHECK (v.secs == Catch::Approx (8.0)); // 64 steps
        size_t n = 0;
        for (auto& vo : v.voices)
        {
            n += vo.notes.size();
            for (auto& x : vo.notes)
            {
                CHECK (x.t >= 0);
                CHECK (x.t < v.secs);
            }
        }
        if (! pt.drum)
        {
            CHECK (v.first == 32);                 // the bass starts in bar 3: its preview starts there
            CHECK (n == 16);                       // four bars of quarter notes
            CHECK (v.voices[0].notes[0].t == 0.0); // the first note right away
        }
        else
            CHECK (n == 8);
    }
}
