#include "assistant/HelperEdits.h"
#include "io/WavWriter.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"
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
    CHECK (said ("BMW") == sounds ("bˌiˌɛmdˈʌbᵊlju."));
    CHECK (said ("skrrt skrrt") == sounds ("skˈɜɹt skˈɜɹt."));
    CHECK (said ("STOP THE BEAT") == said ("stop the beat"));
    CHECK (Pronounce::number (808) == "eight oh eight");
    CHECK (Pronounce::number (1999) == "nineteen ninety nine");
    CHECK (Pronounce::number (120) == "one hundred twenty");
    CHECK (Pronounce::number (2026) == "twenty twenty six");
    // names, brands and slang
    for (auto [w, p] : { std::pair { "Gucci", "ɡˈuʧi." }, { "Versace", "vəɹsˈɑʧi." }, { "Kanye", "kˈɑnjA." }, { "Beyonc\xc3\xa9", "biˈɑnsA." }, { "deadmau5", "dˈɛdmWs." }, { "mp3", "ˌɛmpˌiθɹˈi." }, { "jalape\xc3\xb1o", "hˌɑləpˈAnjO." }, { "rizz", "ɹˈɪz." }, { "ros\xc3\xa9", "ɹOzˈA." }, { "nai\xcc\x88ve", "nIˈiv." } })
    {
        INFO (w);
        const auto n = Pronounce::shared().say (juce::String (juce::CharPointer_UTF8 (w)));
        CHECK (n.sounds == sounds (p));
        CHECK (n.guessed.isEmpty());
        CHECK (n.language == "en");
    }
    CHECK (said ("Gucci's") == sounds ("ɡˈuʧiz."));
    CHECK (said ("808") == said ("eight oh eight"));
    CHECK (said ("...").isEmpty());
    CHECK (said ("").isEmpty());
    // every sound has a number in the model
    CHECK (Pronounce::shared().tokens (said ("Lose control")).size() == static_cast<size_t> (said ("Lose control").length()));
}

TEST_CASE ("AI vocals: other languages", "[voice]")
{
    const auto say = [] (const char* text, const char* language = "") { return Pronounce::shared().say (juce::String (juce::CharPointer_UTF8 (text)), language); };
    // which one it is
    for (auto [text, language] : { std::pair { "te quiero mucho mi amor", "es" }, { "Mañana en la playa", "es" }, { "você não sabe quanto eu te amo", "pt" }, { "ti amo più della mia vita", "it" }, { "je t'aime plus que tout", "fr" },
                                   { "ich liebe dich für immer", "de" }, { "Jeg elsker dig så meget", "da" }, { "kærlighed", "da" }, { "jag älskar dig för alltid", "sv" }, { "kocham cię bardzo mocno", "pl" }, { "seni çok seviyorum", "tr" },
                                   { "minä rakastan sinua", "fi" }, { "szeretlek téged", "hu" }, { "Привет, как дела", "ru" }, { "σε αγαπώ", "el" }, { "君が大好き", "ja" }, { "ありがとう", "ja" }, { "사랑해요", "ko" }, { "我爱你", "zh" }, { "मैं तुमसे प्यार करता हूँ", "hi" },
                                   { "Lose control", "en" }, { "I love you more than me", "en" }, { "Hola amigo, turn it up tonight", "en" }, { "Gucci on my feet", "en" }, { "no no no", "en" }, { "la la la", "en" }, { "Beyoncé", "en" } })
    {
        INFO (text);
        const auto s = say (text);
        CHECK (s.language == language);
        CHECK (s.sounds.length() > 3);
        // (nothing is lost on the way to the model)
        CHECK (Pronounce::shared().tokens (s.sounds).size() == static_cast<size_t> (s.sounds.length()));
    }
    // how they sound
    CHECK (say ("Mañana en la playa").sounds == sounds ("mɑnjˈɑnɑ ˈAn lˈɑ plˈIɑ."));
    CHECK (say ("Привет").sounds == sounds ("prˈivɛt."));
    CHECK (say ("サクラ").sounds == say ("桜の").sounds.replace (sounds ("nO"), ""));
    CHECK (say ("東京", "ja").sounds == say ("とうきょう").sounds);
    CHECK (say ("我爱你。").sounds == say ("我爱你").sounds);
    CHECK (say ("jeg vil have Gucci").sounds.contains (sounds ("ɡˈuʧi"))); // (a brand is itself anywhere)
    // chosen, not found out
    CHECK (say ("amor", "es").sounds == sounds ("ɑmˈɔɹ.").replace (sounds ("ɔ"), "O"));
    CHECK (say ("die nacht", "de").sounds != say ("die nacht", "en").sounds);
    // a foreign word in an English line, and what can only be guessed
    CHECK (say ("Party in København").guessed.size() == 1);
    CHECK (say ("Party in København").language == "en");
    CHECK (say ("مرحبا").sounds.length() > 4);
    CHECK (! say ("مرحبا").guessed.isEmpty());
    CHECK (say ("🔥🔥").sounds.isEmpty());
    CHECK (say ("Fire 🔥 tonight").sounds == say ("Fire tonight").sounds);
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
TEST_CASE ("AI vocals: performed to a song", "[voice]")
{
    // "turn the music up, baby tonight": as the model would say it, 70 ms a sound
    Spoken said;
    said.sounds = juce::String (juce::CharPointer_UTF8 ("tˈɜɹn ðə mjˈuzɪk ˌʌp, bˈAbi tənˈIt."));
    said.lengths.push_back (.1);
    for (auto c = said.sounds.getCharPointer(); ! c.isEmpty(); ++c)
        said.lengths.push_back (*c == 0x2c8 || *c == 0x2cc ? .025 : *c == ' ' ? .025 : *c == ',' ? .3 : .07);
    said.lengths.push_back (.1);
    const auto s = syllablesOf (said);
    REQUIRE (s.size() == 9);
    CHECK (s[0].stress == 1);
    CHECK (s[1].stress == 0);
    CHECK (s[4].stress == .5);
    CHECK (s[4].pause == .5);
    CHECK (s[8].pause == 1);
    CHECK (s[2].hummed);
    CHECK_FALSE (s[0].hummed);
    CHECK_FALSE (s[2].wordEnd);
    CHECK (s[3].wordEnd);
    for (size_t i = 0; i < s.size(); ++i)
    {
        CHECK (s[i].from <= s[i].vowel);
        CHECK (s[i].vowel < s[i].vowelEnd);
        CHECK (s[i].vowelEnd <= s[i].to);
        if (i > 0)
            CHECK (s[i].from >= s[i - 1].to - 1e-9);
    }
    double onStrong = 0, all = 0;
    for (const double bpm : { 70.0, 92.0, 120.0, 140.0, 174.0 })
        for (const double sing : { .1, .9 })
            for (int take = 0; take < 6; ++take)
            {
                CAPTURE (bpm, sing, take);
                Feel f;
                f.melodic = sing;
                f.swing = take == 1 ? .4 : 0;
                f.halfTime = bpm == 140;
                f.notes[9] = f.notes[0] = f.notes[4] = 1; // A minor
                const auto p = perform (s, f, bpm, 9, true, 57, {}, take);
                REQUIRE (p.sung.size() == s.size());
                CHECK (p.stepsInBeat == (f.halfTime && take % 3 == 2 ? 3 : 4));
                CHECK (p.sung[0].step == 0);
                const double lead = p.sung[0].vowel;
                CHECK (lead <= .0751);
                double strong = 0;
                for (size_t i = 0; i < p.sung.size(); ++i)
                {
                    const auto& g = p.sung[i];
                    // on the grid of the song, one after the other, on notes of its key
                    CHECK (std::abs (g.vowel - lead - stepTime (g.step, p.stepsInBeat, bpm, f.swing)) < 1e-6);
                    CHECK (g.vowelEnd > g.vowel);
                    CHECK (g.end >= g.vowelEnd);
                    if (i > 0)
                    {
                        CHECK (g.step > p.sung[i - 1].step);
                        CHECK (g.vowel >= p.sung[i - 1].end - 1e-6);
                    }
                    const int pc = (static_cast<int> (g.note) + 3) % 12;
                    CHECK ((pc == 0 || pc == 2 || pc == 3 || pc == 5 || pc == 7 || pc == 8 || pc == 10));
                    CHECK (std::abs (g.note - 57) < 13);
                    strong += s[i].stress == 1 && g.step % (p.stepsInBeat / 2) == 0 ? 1 : 0;
                }
                CHECK (strong >= 2); // (of four)
                onStrong += strong;
                all += 4;
                CHECK (std::abs (p.seconds - (s.back().to - s[0].from)) < 3);
                // time only runs forward, in the result and in the speech
                for (size_t i = 1; i < p.walk.size(); ++i)
                {
                    CHECK (p.walk[i].first >= p.walk[i - 1].first - 1e-9);
                    CHECK (p.walk[i].second >= p.walk[i - 1].second - 1e-9);
                }
                // the same every time; another take is another one
                const auto again = perform (s, f, bpm, 9, true, 57, {}, take);
                CHECK (again.seconds == p.seconds);
                CHECK (again.sung[3].note == p.sung[3].note);
            }
    CHECK (onStrong / all > .75);
    const auto first = perform (s, {}, 120, 9, true, 57, {}, 0);
    int others = 0;
    for (int take = 1; take < 5; ++take)
    {
        const auto p = perform (s, {}, 120, 9, true, 57, {}, take);
        for (size_t i = 0; i < s.size(); ++i)
            others += p.sung[i].step != first.sung[i].step || p.sung[i].note != first.sung[i].note ? 1 : 0;
    }
    CHECK (others > 8);
    // one short word, a long text, and nothing at all
    Spoken yo { "jO.", { .1, .07, .2, .1, .1 } };
    CHECK (perform (syllablesOf (yo), {}, 120, 9, true, 57, {}, 0).sung.size() == 1);
    CHECK (syllablesOf ({}).empty());
    CHECK (perform ({}, {}, 120, 9, true, 57, {}, 0).sung.empty());
    Spoken much;
    much.lengths.push_back (.1);
    for (int i = 0; i < 130; ++i)
    {
        much.sounds << "bi ";
        much.lengths.insert (much.lengths.end(), { .05, .1, .03 });
    }
    CHECK (perform (syllablesOf (much), {}, 120, 9, true, 57, {}, 0).sung.size() == 130);
    // through to the sound: the hum, on the plan's note
    Ask a;
    a.way = Way::song;
    a.feel.melodic = 1;
    Spoken la { "mA.", { .05, .05, .8, .05, .05 } };
    const auto m = shape (hum(), a, la);
    REQUIRE (m.problem.isEmpty());
    REQUIRE (m.plan.sung.size() == 1);
    CHECK (std::abs (static_cast<double> (m.channels[0].size()) / 44100 - m.plan.seconds) < .1);
    const double hz = 440 * std::pow (2, (m.plan.sung[0].note - 69) / 12);
    CHECK (at (m.channels[0], hz, 44100) > 4 * at (m.channels[0], hz * 1.12, 44100));
}

TEST_CASE ("AI vocals: what a song is like", "[voice]")
{
    using namespace bb;
    const auto& sounds2 = model::SoundCatalog::builtIn();
    const auto demo = assistant::songFeel (model::demo (sounds2));
    CHECK (demo.heard);
    CHECK_FALSE (demo.halfTime);
    CHECK (demo.about.contains ("122 BPM"));
    CHECK (demo.about.contains ("kick on every beat"));
    CHECK (demo.notes[9] > 0);
    const auto empty = assistant::songFeel (model::blank (16, 140, sounds2));
    CHECK_FALSE (empty.heard);
    CHECK (empty.notes[0] == 0);
}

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
        // (the song: bpm, melodic, key, take)
        if (const auto f = juce::StringArray::fromTokens (p[4], " ", {}); f.size() > 3)
        {
            a.bpm = f[0].getDoubleValue();
            a.feel.melodic = f[1].getDoubleValue();
            a.key = f[2].getIntValue();
            a.take = f[3].getIntValue();
            a.feel.halfTime = a.bpm > 130;
            a.feel.energy = .6;
        }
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
        std::cout << f.getFileName() << "\t" << l << "\t" << juce::String (static_cast<double> (b.getNumSamples()) / 44100, 2) << " s, made in " << juce::roundToInt (ms) << " ms; " << Pronounce::shared().say (a.text).sounds.toStdString() << [&m]
        {
            juce::String s;
            for (auto& g : m.plan.sung)
                s << " " << g.step << ":" << g.note << (g.last ? "|" : "");
            return s.toStdString();
        }() << (m.guessed.isEmpty() ? "" : "  guessed " + m.guessed.joinIntoString (", ").toStdString()) << "\n";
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
