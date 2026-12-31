#include "io/WavWriter.h"
#include "vocals/AiVocal.h"
#include "vocals/Pronounce.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <iostream>
#include <numbers>

using namespace bb::voice;

namespace
{
juce::String said (const char* text) { return Pronounce::shared().say (juce::String (juce::CharPointer_UTF8 (text))).sounds; }
juce::String sounds (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

// something voice-like: 150 Hz with overtones, one second, fading in and out
std::vector<double> hum (double hz = 150, double seconds = 1)
{
    std::vector<double> x (static_cast<size_t> (24000 * seconds));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double> (i) / 24000, fade = std::min ({ 1.0, t / .05, (seconds - t) / .05 });
        for (int k = 1; k <= 20; ++k)
            x[i] += .2 / k * fade * std::sin (2 * std::numbers::pi * hz * k * t);
    }
    return x;
}
// how strongly a note sounds, against the whole
double at (const std::vector<float>& x, double hz, double rate)
{
    double c = 0, s = 0;
    const size_t a = x.size() / 4, b = x.size() * 3 / 4;
    for (size_t i = a; i < b; ++i)
    {
        const double p = 2 * std::numbers::pi * hz * static_cast<double> (i) / rate;
        c += x[i] * std::cos (p);
        s += x[i] * std::sin (p);
    }
    return std::sqrt (c * c + s * s) / static_cast<double> (b - a);
}
} // namespace

TEST_CASE ("AI vocals: how words are said", "[voice]")
{
    REQUIRE (Pronounce::shared().ready());
    CHECK (said ("Lose control") == sounds ("lˈuz kəntɹˈOl."));
    // punctuation makes pauses; "the" and "to" depend on what follows
    CHECK (said ("Stop, the beat!") == sounds ("stˈɑp, ðə bˈit!"));
    CHECK (said ("the end").startsWith (sounds ("ði")));
    CHECK (said ("to me").startsWith (sounds ("tə")));
    CHECK (said ("Ooh") == sounds ("ˈuː."));
    // made from words that are in the list
    for (const auto* w : { "falls", "runnin'", "vibin", "drippin", "yeahhhh", "nooooo", "she's", "they'll", "ghosts'", "caf\xc3\xa9", "don\xe2\x80\x99t" })
    {
        INFO (w);
        const auto s = Pronounce::shared().say (juce::String (juce::CharPointer_UTF8 (w)));
        CHECK (s.sounds.length() > 2);
        CHECK (s.guessed.isEmpty());
    }
    CHECK (said ("falls").endsWith ("lz."));
    CHECK (said ("runnin'").endsWith ("n."));
    // in no list: guessed, and it says so
    const auto s = Pronounce::shared().say ("skrrtify the beatbench");
    CHECK (s.guessed == juce::StringArray { "skrrtify", "beatbench" });
    CHECK (s.sounds.contains (sounds ("bˈitbˌɛnʧ")));
    // letters and numbers
    CHECK (said ("BMW") == sounds ("bˈi ˈɛm dˈʌbᵊlju."));
    CHECK (said ("skrrt skrrt") == sounds ("skˈɜɹt skˈɜɹt."));
    CHECK (said ("STOP THE BEAT") == said ("stop the beat"));
    CHECK (Pronounce::number (808) == "eight oh eight");
    CHECK (Pronounce::number (1999) == "nineteen ninety nine");
    CHECK (Pronounce::number (120) == "one hundred twenty");
    CHECK (Pronounce::number (2026) == "twenty twenty six");
    CHECK (said ("808") == said ("eight oh eight"));
    CHECK (said ("...").isEmpty());
    CHECK (said ("").isEmpty());
    // every sound has a number in the model
    CHECK (Pronounce::shared().tokens (said ("Lose control")).size() == static_cast<size_t> (said ("Lose control").length()));
}

TEST_CASE ("AI vocals: which voice is meant", "[voice]")
{
    const auto who = [] (const char* t) { const int i = singerFor (t); return i < 0 ? juce::String ("-") : juce::String (singers()[static_cast<size_t> (i)].id); };
    CHECK (who ("a deep man") == "onyx");
    CHECK (who ("nova") == "nova");
    CHECK (who ("a british guy") == "george");
    CHECK (who ("a whispering girl") == "nicole");
    CHECK (who ("a woman") == "heart");
    CHECK (who ("whatever") == "-");
}

TEST_CASE ("AI vocals: singing and effects", "[voice]")
{
    Ask a;
    const auto plain = shape (hum(), a);
    REQUIRE (plain.problem.isEmpty());
    REQUIRE (plain.channels.size() == 1);
    CHECK (std::abs (static_cast<double> (plain.channels[0].size()) / 44100 - 1) < .06);
    CHECK_FALSE (plain.root.has_value());

    // held on A3 (220 Hz) for two seconds
    a.way = Way::note;
    a.note = 57;
    a.seconds = 2;
    const auto sung = shape (hum(), a);
    REQUIRE (sung.channels.size() == 1);
    CHECK (sung.root == 57);
    CHECK (static_cast<double> (sung.channels[0].size()) / 44100 > 1.9);
    CHECK (at (sung.channels[0], 220, 44100) > 5 * at (sung.channels[0], 150, 44100));

    // every effect gives something to hear, not too loud, whatever way it is said
    for (const auto way : { Way::spoken, Way::note, Way::tune })
        for (size_t e = 0; e < effects().size(); ++e)
        {
            INFO (effects()[e].id << ", way " << static_cast<int> (way));
            Ask b;
            b.way = way;
            b.effect = static_cast<Effect> (e);
            const auto m = shape (hum(), b);
            REQUIRE (m.problem.isEmpty());
            CHECK (m.channels.size() == (b.effect == Effect::wide ? 2u : 1u));
            CHECK (m.channels.front().size() == m.channels.back().size());
            float peak = 0;
            bool fine = true;
            for (auto& c : m.channels)
                for (const float v : c)
                {
                    peak = std::max (peak, std::abs (v));
                    fine = fine && std::isfinite (v);
                }
            CHECK (fine);
            CHECK (peak > .2f);
            CHECK (peak < .95f);
        }
    // silence is said to be silence
    CHECK (shape (std::vector<double> (24000, 0.0), {}).problem.isNotEmpty());
}

// Real words with the real voices: BB_VOICES=<the folder they were downloaded to>, BB_VOICE_OUT=<where the .wav files go>,
// BB_VOICE_LINES=<file: voice, way, effect, text, separated by tabs>
TEST_CASE ("AI vocals, for real", "[.voices]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("BB_VOICES", {})), out (juce::SystemStats::getEnvironmentVariable ("BB_VOICE_OUT", {}));
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_VOICE_LINES", {})).readLines (lines);
    Voices v (folder);
    REQUIRE (v.installed());
    int n = 0;
    for (auto& l : lines)
    {
        const auto p = juce::StringArray::fromTokens (l, "\t", {});
        if (p.size() < 4)
            continue;
        Ask a;
        a.text = p[3];
        a.singer = std::max (0, singerFor (p[0]));
        for (size_t i = 0; i < singers().size(); ++i)
            if (p[0] == singers()[i].id)
                a.singer = static_cast<int> (i);
        const auto index = [] (const std::vector<Named>& all, const juce::String& id) { for (size_t i = 0; i < all.size(); ++i) if (id == all[i].id) return static_cast<int> (i); return 0; };
        a.way = static_cast<Way> (index (ways(), p[1]));
        a.effect = static_cast<Effect> (index (effects(), p[2]));
        a.note = singers()[static_cast<size_t> (a.singer)].note;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto m = v.make (a);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        INFO (l << ": " << m.problem);
        CHECK (m.problem.isEmpty());
        if (m.problem.isNotEmpty())
            continue;
        juce::AudioBuffer<float> b (static_cast<int> (m.channels.size()), static_cast<int> (m.channels[0].size()));
        for (size_t c = 0; c < m.channels.size(); ++c)
            b.copyFrom (static_cast<int> (c), 0, m.channels[c].data(), static_cast<int> (m.channels[c].size()));
        const auto f = out.getChildFile (juce::String (n++).paddedLeft ('0', 2) + ".wav");
        REQUIRE (bb::io::writeWav (f, b, 44100, 16).wasOk());
        std::cout << f.getFileName() << "\t" << l << "\t" << juce::String (static_cast<double> (b.getNumSamples()) / 44100, 2) << " s, made in " << juce::roundToInt (ms) << " ms; " << Pronounce::shared().say (a.text).sounds.toStdString() << (m.guessed.isEmpty() ? "" : "  guessed " + m.guessed.joinIntoString (", ").toStdString()) << "\n";
    }
}

// The real download (101 MB): BB_VOICE_DOWNLOAD=<an empty folder>
TEST_CASE ("the voices are downloaded and checked", "[.voicedownload]")
{
    const juce::File folder (juce::SystemStats::getEnvironmentVariable ("BB_VOICE_DOWNLOAD", {}));
    REQUIRE (folder.isDirectory());
    bb::voice::Voices v (folder);
    REQUIRE_FALSE (v.installed());
    std::atomic<bool> stop { true };
    CHECK (v.install (stop, [] (double, const juce::String&) {}).failed()); // stopped at once
    CHECK_FALSE (v.installed());
    stop = false;
    double last = 0;
    bool back = false;
    const auto r = v.install (stop, [&] (double p, const juce::String&) { back = back || p < last - 1e-9; last = p; });
    INFO (r.getErrorMessage());
    REQUIRE (r.wasOk());
    CHECK (v.installed());
    CHECK_FALSE (back);
    CHECK (last > .99);
    bb::voice::Ask a;
    a.text = "It works";
    const auto first = v.make (a);
    CHECK (first.problem.isEmpty());
    const auto same = v.make (a); // (remembered: the same sound)
    CHECK (same.channels == first.channels);
    CHECK (v.remove().wasOk());
    CHECK_FALSE (v.installed());
}
