#include "assistant/HelperGraph.h"
#include "assistant/HelperVocals.h"
#include "assistant/HelperWords.h"
#include "assistant/Prompt.h"
#include "graph/Beats.h"
#include "graph/Compose.h"
#include "graph/Voices.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/SoundLibrary.h"
#include "vocals/AiVocal.h"

#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace bb;

TEST_CASE ("typed words for a vocal are understood", "[voice]")
{
    struct Line { const char* said; const char* text; const char* voice; const char* style; const char* effect; bool add; };
    for (auto& l : std::vector<Line> {
             { "make a vocal that says lose control", "lose control", "", "song", "none", false },
             { "Make a vocal that says \"Don't stop the music\" please", "Don't stop the music", "", "song", "none", false },
             { "can you make a vocal saying I'm falling again", "I'm falling again", "", "song", "none", false },
             { "add a girl singing \"take me higher\" to the beat", "take me higher", "heart", "song", "none", true },
             { "add a vocal that says run the city to my song", "run the city", "", "song", "none", true },
             { "say drop the bass in a deep voice", "drop the bass", "onyx", "song", "none", false },
             { "say lose control", "lose control", "", "song", "none", false },
             { "create a robot voice that says welcome to the machine", "welcome to the machine", "", "song", "robot", false },
             { "make a man say let's go with a british accent and add it to the beat", "let's go", "george", "song", "none", true },
             { "sing I can't stop thinking about you", "I can't stop thinking about you", "", "song", "none", false },
             { "make an auto-tuned voice singing all night long baby", "all night long baby", "", "tune", "none", false },
             { "whisper close your eyes", "close your eyes", "nicole", "spoken", "whisper", false },
             { "generate a voice that says 'destroy them all' in a demon voice", "destroy them all", "", "song", "demon", false },
             { "i want a producer tag that says Mac on the beat", "Mac on the beat", "", "spoken", "none", false },
             { "make a vocal that says dance to the beat", "dance to the beat", "", "song", "none", false },
             { "put a voice saying bounce on the track", "bounce", "", "song", "none", true },
             { "make a vocal that says hello in a normal voice", "hello", "", "spoken", "none", false },
             { "sing baby", "baby", "", "note", "none", false },
             { "make a vocal that says midnight by echo", "midnight", "echo", "song", "none", false },
             { "make a vocal that says midnight by onyx", "midnight", "onyx", "song", "none", false } })
    {
        CAPTURE (l.said);
        const auto r = assistant::vocalWords (l.said);
        REQUIRE (r);
        REQUIRE (r->actions.size() == 1);
        const auto& a = r->actions[0];
        CHECK (js::get (a, "do").toString() == "aiVocal");
        CHECK (js::get (a, "text").toString() == l.text);
        CHECK (js::get (a, "voice").toString() == l.voice);
        CHECK (js::get (a, "style").toString() == l.style);
        CHECK (js::get (a, "effect").toString() == l.effect);
        CHECK (js::truthy (js::get (a, "add")) == l.add);
    }
    // only the window
    for (auto* s : { "open ai vocals", "ai vocal studio", "make an ai vocal", "how do I make an ai vocal?", "make a vocal that says something", "text to speech", "how can i type the words for a vocal" })
    {
        CAPTURE (s);
        const auto r = assistant::vocalWords (s);
        REQUIRE (r);
        CHECK (js::get (r->actions[0], "text").toString().isEmpty());
    }
    // about something else
    for (auto* s : { "make the vocals louder", "add a vocal track", "add some vocal chops", "make a beat that sounds like a robot", "say hi", "say something nice", "sing along", "open the vocal studio", "how do I record my voice?",
                     "put reverb on the vocals", "add a choir", "make a vox pattern", "what does the robot preset do?", "tune the vocals to C minor", "turn the vocal down and the lead up", "say that again", "Let's say 100 BPM, that's roughly how fast I play", "say 90 bpm", "say around 20% louder", "add a vocal chop to the chorus",
                     "add a lead with the notes C D E" })
    {
        CAPTURE (s);
        CHECK_FALSE (assistant::vocalWords (s));
    }
}

TEST_CASE ("My sounds remembers an AI vocal's note", "[voice]")
{
    model::SoundLibrary a, b;
    const auto f = a.newFolder ({}, "AI vocals");
    a.addItem ("s1", "Tonight", f, 1.2, 1);
    a.addItem ("s2", "Loop", {}, 2, 2);
    a.setRoot ("s1", 57);
    CHECK_FALSE (a.toVar().getProperty ("items", {})[1].hasProperty ("root"));
    b.fromVar (a.toVar());
    CHECK (b.bySid ("s1")->root == 57);
    CHECK (b.bySid ("s2")->root == -1);
    model::SoundLibrary c;
    c.merge (a.toVar());
    CHECK (c.bySid ("s1")->root == 57);
}

TEST_CASE ("Helper: the musical graph", "[helper]")
{
    const auto S = bb::model::demo();
    juce::Random rnd (1);
    const auto first = [&] (const char* words)
    {
        const auto r = bb::assistant::local (words, S, rnd);
        for (auto& a : r.actions)
            if (bb::js::get (a, "do").toString() == "graph")
                return "graph " + bb::js::get (a, "title").toString();
        return r.actions.isEmpty() ? juce::String() : bb::js::get (r.actions[0], "do").toString() + " " + bb::js::get (r.actions[0], "window").toString();
    };
    CHECK (first ("make a hardtekk beat using only math") == "graph Hardtekk beat");
    CHECK (first ("create a phonk song with equations") == "graph Phonk beat");
    CHECK (first ("make a trap beat out of formulas") == "graph Trap beat");
    CHECK (first ("open the graph") == "open graph");
    CHECK (first ("open the musical graph") == "open graph");
    CHECK (! first ("make a trap beat").startsWith ("graph"));
    CHECK (first ("make a math rock beat").startsWith ("graph") == false);
}

TEST_CASE ("Graph: melodies of a kind, as equations", "[graph][helper]")
{
    using namespace bb::graph;
    Tune minorKey, majorKey;
    majorKey.scale = { true, false, true, false, true, true, false, true, false, true, false, true };
    juce::Random rnd (4);
    juce::StringArray kinds { "" };
    for (auto& m : moods())
        kinds.add (m.id);
    for (auto& mood : kinds)
        for (const auto part : { Part::melody, Part::arpeggio, Part::bass, Part::chords, Part::wave })
            for (const auto* t : { &minorKey, &majorKey })
                for (int round = 0; round < 3; ++round)
                {
                    Sheet s;
                    s.bars = round == 2 ? 4 : 2;
                    s.lines = compose ({ part, mood }, s, *t, rnd);
                    REQUIRE (! s.lines.empty());
                    const Score score (s, *t);
                    for (int i = 0; i < static_cast<int> (s.lines.size()); ++i)
                    {
                        const auto& l = s.lines[static_cast<size_t> (i)];
                        CAPTURE (mood, static_cast<int> (part), l.name, l.y, l.loud);
                        CHECK (score.problem (i).isEmpty());
                        const auto v = voices (score, i, 8000);
                        REQUIRE (v.size() == 1);
                        CHECK (v[0].notes.size() >= 2);
                        for (auto& n : v[0].notes)
                        {
                            CHECK (n.pitch >= 24);
                            CHECK (n.pitch <= 100);
                            if (l.inKey)
                                CHECK (t->scale[static_cast<size_t> (((n.pitch - t->root()) % 12 + 12) % 12)]);
                        }
                        CHECK (describe (score, i).length() > 20);
                    }
                }
    // the same equation, moved and sped up
    const auto up = [] (const char* y, double by) { return moved (y, by).value_or ("none"); };
    CHECK (up ("12 + 7sin(pi x)", 12) == "24 + 7sin(pi x)");
    CHECK (up ("-12 + 7sin(pi x)", 12) == "7sin(pi x)");
    CHECK (up ("42e^(-14{x}) - 14", -12) == "42e^(-14{x}) - 26");
    CHECK (up ("36e^(-5{4x}) - 14 {hit(mod(4x, 8), 0, 3, 6)}", 2) == "36e^(-5{4x}) - 12 {hit(mod(4x, 8), 0, 3, 6)}");
    CHECK (up ("10 {mod(x, 2) >= 1}", 2) == "12 {mod(x, 2) >= 1}");
    CHECK (up ("7{x}", 5) == "7{x} + 5");
    CHECK (up ("{x < 4: 0, 5}", 12) == "{x < 4: 0, 5} + 12");
    CHECK (up ("6 +", 12) == "none");
    CHECK (faster ("pick(4x, 0, 3) + sin(pi x/2) + {x/8}", 2) == "pick(8x, 0, 3) + sin(pi x) + {x/4}");
    CHECK (faster ("max(x, 1) + e^(-2{2x})", .5) == "max(x/2, 1) + e^(-2{x})");
    CHECK (faster ("x^2 + 0.5x", 2) == "(2x)^2 + x");
    CHECK (limited ("12 {{x} < .5}", "{euclid(3, 8, 2x)}") == "12 {euclid(3, 8, 2x)}");
    CHECK (limited ("7{x}", "{x > 2}") == "7{x} {x > 2}");
    // a riser at the end of the loop, all through it
    Line riser { "Riser", "24 + 9(x - 6) + 1sin(12pi x) {x >= 6}", "(x - 6)/2", Sound::saw, .4, 0, false, true };
    REQUIRE (repeat (riser, 8));
    CHECK (riser.y == "24 + 9mod(x, 2) + 1sin(12pi x)");
    CHECK (riser.loud == "mod(x, 2)/2");
    CHECK_FALSE (repeat (riser, 8));
    Sheet r;
    r.lines.push_back (riser);
    const auto rises = voices (Score (r, minorKey), 0, 8000);
    REQUIRE (rises.size() == 1);
    CHECK (rises[0].notes.size() == 4);
    Line whole { "", "3x {x >= 4}", "", Sound::saw, .4, 0, false, true };
    REQUIRE (repeat (whole, 8));
    CHECK (whole.y == "3(4 + mod(x, 4))");
    // drawn but not heard: the rise that was for the end, every time round; anything else at full loudness
    Sheet quiet;
    quiet.lines.push_back ({ "Riser", "24 + 9mod(x, 2)", "(x - 6)/2", Sound::saw, .4, 0, false, true });
    quiet.lines.push_back ({ "", "12", "x - 3", Sound::saw, .4, 0, false, true });
    CHECK (Score (quiet, minorKey).silentPart (0) == std::pair { 0.0, 6.0 });
    makeAudible (quiet, 0, minorKey);
    makeAudible (quiet, 1, minorKey);
    CHECK (quiet.lines[0].loud == "mod(x, 2)/2");
    CHECK (quiet.lines[1].loud.isEmpty());
    // an AI's changes, by number or by name
    auto s = examples()[1];
    const auto y1 = s.lines[0].y;
    const auto c = changed (s, juce::JSON::parse (R"({"do":"graph","change":[{"line":2,"y":"-12"},{"line":"Kick","vol":0.2}],"add":[{"name":"New","y":"12 + x","snd":"bell"}],"remove":[5]})"));
    CHECK (c.lines.size() == s.lines.size());
    CHECK (c.lines[0].y == y1);
    CHECK (c.lines[1].y == "-12");
    CHECK (c.lines[2].volume == .2);
    CHECK (c.lines.back().sound == Sound::bell);
    CHECK (c.title == s.title);
}

TEST_CASE ("Helper: it reads and changes the graph", "[graph][helper]")
{
    using namespace bb::graph;
    auto S = bb::model::demo();
    juce::Random rnd (3);
    const auto ask = [&] (const juce::String& words, bool front = false)
    {
        bb::assistant::lookingAt (front, {});
        const auto r = bb::assistant::local (words, S, rnd);
        bb::assistant::lookingAt (false, {});
        if (juce::SystemStats::getEnvironmentVariable ("BB_GRAPH_SAY", {}).isNotEmpty())
            printf ("> %s\n%s\n\n", words.toRawUTF8(), r.say.toRawUTF8());
        return r;
    };
    // it does it: the project's graph is the changed one
    const auto does = [&] (const juce::String& words, bool front = false)
    {
        const auto r = ask (words, front);
        CAPTURE (words, r.say);
        REQUIRE (r.actions.size() == 1);
        REQUIRE (js::get (r.actions[0], "do").toString() == "graph");
        const auto s = Sheet::from (r.actions[0]);
        REQUIRE (! s.lines.empty());
        const Score score (s, bb::assistant::tuneOf (S));
        for (int i = 0; i < static_cast<int> (s.lines.size()); ++i)
            CHECK (score.problem (i).isEmpty());
        js::set (S, "graph", s.toVar());
        return s;
    };
    const auto parts = [&] (const Sheet& s, int i) { return voices (Score (s, bb::assistant::tuneOf (S)), i, 8000); };
    const auto low = [&] (const Sheet& s, int i) { int p = 200; for (auto& v : parts (s, i)) for (auto& n : v.notes) p = std::min (p, n.pitch); return p; };
    const auto count = [&] (const Sheet& s, int i) { size_t n = 0; for (auto& v : parts (s, i)) n += v.notes.size(); return n; };

    // without a graph: a new one
    auto s = does ("make a sad melody with equations");
    CHECK (s.title == "Sad melody");
    CHECK (s.lines.size() == 1);
    CHECK (s.lines[0].sound == Sound::bell);
    const auto first = s.lines[0].y;
    CHECK (does ("add an arpeggio to the graph").lines.size() == 2);
    CHECK (does ("add a dark bassline to the graph").lines.size() == 3);
    s = does ("add a kick and hats", true);
    CHECK (s.lines.size() == 5);
    CHECK (s.lines[0].y == first);

    // changes, by number, by name, and "it" with the graph in front
    const int was = low (s, 0);
    s = does ("make line 1 an octave higher");
    CHECK (low (s, 0) == was + 12);
    s = does ("move line 1 down 3 semitones");
    CHECK (low (s, 0) <= was + 12 - 2);
    const auto notes = count (s, 0);
    s = does ("make the melody twice as fast", true);
    CHECK (count (s, 0) > notes);
    s = does ("make it slower", true);
    CHECK (count (s, 0) == notes);
    CHECK (does ("change line 1 to a saw").lines[0].sound == Sound::saw);
    s = does ("make the kick in the graph louder and grittier");
    CHECK (s.lines[3].grit > .5);
    CHECK (s.lines[3].volume > .85);
    CHECK (does ("set the volume of line 2 to 20%").lines[1].volume == .2);
    s = does ("make it happier", true);
    CHECK (s.lines.size() == 5);
    CHECK (s.lines[0].y != first);
    const auto happy = s.lines[0].y;
    CHECK (does ("give me a different melody", true).lines[0].y != happy);
    CHECK_FALSE (does ("mute the hats", true).lines[4].on);
    CHECK (does ("add a harmony to line 1").lines.back().y.startsWith ("y1"));
    CHECK (does ("remove the hats", true).lines.size() == 5);
    CHECK (does ("make the graph 4 bars").bars == 4);
    // typed equations
    CHECK (does ("line 2 = 12 + 7sin(pi x)").lines[1].y == "12 + 7sin(pi x)");
    CHECK (does ("change line 2 to pick(2x, 0, 3, 7)").lines[1].y == "pick(2x, 0, 3, 7)");
    CHECK (does ("add the equation 5cos(pi x/4) + 12").lines.back().y == "5cos(pi x/4) + 12");
    CHECK (ask ("line 2 = 12 + 7sin(").actions.isEmpty());
    CHECK (ask ("line 9 = 12 + x").say.contains ("no line 9"));

    // what it is
    s = Sheet::from (js::get (S, "graph"));
    CHECK (ask ("what does line 1 do?").say.contains (s.lines[0].y));
    CHECK (ask ("explain the graph").say.contains ("lines:"));
    CHECK (ask ("explain this", true).say.contains ("Kick"));
    CHECK (ask ("what can you do with the graph? help me").say.isNotEmpty());
    CHECK (ask ("make line 12 higher").say.contains ("no line 12"));

    // the riser of an example, over and over
    js::set (S, "graph", examples()[0].toVar());
    CHECK (count (does ("make the riser keep repeating", true), 6) == 4);

    // the rest of the program is still the rest of the program
    for (auto* words : { "make a trap beat in the channel rack", "turn up the kick in the mixer", "where is the mixer?", "undo", "set the tempo to 140" })
        for (const bool front : { false, true })
        {
            const auto r = ask (words, front);
            CAPTURE (words, front, r.say);
            for (auto& a : r.actions)
                CHECK (js::get (a, "do").toString() != "graph");
        }
    for (auto* words : { "make a trap beat", "another beat", "make a sad melody", "make the bass louder", "make it darker", "add an arpeggio", "write a melody in A minor" })
        for (auto& a : ask (words).actions)
            CHECK (js::get (a, "do").toString() != "graph");
    // every kind, in plain words
    for (auto& m : moods())
        CHECK (does (juce::String ("make a ") + m.id + " melody with math").lines[0].y.isNotEmpty());
    // the online assistants see it, by line
    const auto seen = bb::assistant::summary (S, {});
    CHECK (js::toNumber (js::get (js::get (js::get (seen, "graph"), "lines")[1], "line")) == 2);
}

TEST_CASE ("Graph: since, the time from the last hit", "[graph]")
{
    using namespace bb::graph;
    CHECK (sinceHit ("x---x---x---x---") == "{x}");
    CHECK (sinceHit ("x-x-x-x-x-x-x-x-") == "{2x}");
    CHECK (sinceHit ("----x-------x---") == "since(mod(x, 2), 1)");
    CHECK (sinceHit ("x------x-x------") == "since(mod(x, 4), 0, 1.75, 2.25)");
    Sheet s;
    s.lines.push_back ({ "", "since(mod(x, 4), 1, 2.5)", "", Sound::sine, .5, 0, false, true });
    const Score score (s, {});
    const double x[] { .5, 1.25, 2.4, 2.5, 3.5, 5.5 };
    double y[6], v[6];
    score.at (0, x, 6, y, v);
    CHECK (std::isnan (y[0]));
    for (auto [i, want] : { std::pair { 1, .25 }, { 2, 1.4 }, { 3, 0.0 }, { 4, 1.0 }, { 5, .5 } })
        CHECK (std::abs (y[i] - want) < 1e-6);
    // an example's name goes when it is something else
    auto h = examples()[0];
    CHECK_FALSE (outgrown (h));
    h.lines[0].volume = .1;
    CHECK_FALSE (outgrown (h));
    h.lines[0].y = "12";
    CHECK (outgrown (h));
    h.lines.clear();
    CHECK (outgrown (h));
    h.title = "Mine";
    CHECK_FALSE (outgrown (h));
}

TEST_CASE ("Graph: a beat of any style", "[graph][helper]")
{
    using namespace bb::graph;
    juce::Random rnd (11);
    auto S = bb::model::demo();
    const bool show = juce::SystemStats::getEnvironmentVariable ("BB_GRAPH_SAY", {}).isNotEmpty();
    for (auto* style : { "uk drill", "trap", "house", "deep house", "techno", "hardtekk", "phonk", "lofi", "boom bap", "drum and bass", "liquid", "dubstep", "uk garage", "jersey club", "reggaeton", "afrobeats", "amapiano", "synthwave", "chiptune", "disco", "funk", "rock", "metal", "jazz",
                         "bossa nova", "reggae", "country", "trance", "hyperpop", "pop", "rnb", "ambient", "cinematic", "hardstyle", "rage", "plugg", "travis scott", "drake", "daft punk", "sad trap", "happy", "dark", "chill" })
        for (int round = 0; round < 3; ++round)
        {
            if (round == 2)
                bb::js::set (S, "scale", "major");
            else
                bb::js::set (S, "scale", "minor");
            const auto r = bb::assistant::graphBeat (style, S, rnd);
            REQUIRE (! r.actions.isEmpty());
            const auto s = Sheet::from (r.actions.getLast());
            CAPTURE (style, s.title, s.madeFor);
            CHECK (s.title.endsWith ("beat"));
            CHECK (s.lines.size() >= 6);
            CHECK (s.lines.size() <= mostLines);
            CHECK (s.madeFor >= 50);
            auto tune = bb::assistant::tuneOf (S);
            tune.bpm = s.madeFor;
            const Score score (s, tune);
            std::vector<std::vector<float>> parts;
            std::vector<std::pair<const std::vector<float>*, double>> all;
            if (show && round == 0)
                printf ("\n%s (%d BPM)\n", s.title.toRawUTF8(), juce::roundToInt (s.madeFor));
            for (int i = 0; i < static_cast<int> (s.lines.size()); ++i)
            {
                const auto& l = s.lines[static_cast<size_t> (i)];
                CAPTURE (l.name, l.y, l.loud);
                CHECK (score.problem (i).isEmpty());
                CHECK_FALSE (score.silentPart (i));
                parts.push_back (score.render (i, 16000));
                double sum = 0;
                for (const float v : parts.back())
                    sum += v * v;
                const double db = 10 * std::log10 (sum / static_cast<double> (std::max<size_t> (1, parts.back().size())) * l.volume * l.volume + 1e-12);
                CHECK (db > -48);
                CHECK (db < -5);
                if (show && round == 0)
                    printf ("  %-12s %6.1f dB  %-9s %s   |   %s\n", l.name.toRawUTF8(), db, sounds()[static_cast<size_t> (l.sound)].id, l.y.toRawUTF8(), l.loud.toRawUTF8());
            }
            for (size_t i = 0; i < parts.size(); ++i)
                all.emplace_back (&parts[i], s.lines[i].volume);
            const auto m = bb::graph::mix (all);
            double sum = 0;
            for (const float v : m)
                sum += v * v;
            const double db = 10 * std::log10 (sum / static_cast<double> (m.size()) + 1e-12);
            if (show && round == 0)
                printf ("  together %.1f dB\n", db);
            CHECK (db > -22);
            CHECK (db < -4);
        }
}

TEST_CASE ("Helper: beats from equations, in many words", "[graph][helper]")
{
    using namespace bb::graph;
    juce::Random rnd (5);
    const auto demo = bb::model::demo();
    const auto ask = [&] (const juce::String& words, const juce::var& S, bool front)
    {
        bb::assistant::lookingAt (front, {});
        const auto r = bb::assistant::local (words, S, rnd);
        bb::assistant::lookingAt (false, {});
        return r;
    };
    const auto titled = [&] (const juce::String& words, const juce::var& S, bool front)
    {
        const auto r = ask (words, S, front);
        for (auto& a : r.actions)
            if (js::get (a, "do").toString() == "graph")
                return js::truthy (js::get (a, "clear")) ? juce::String ("cleared") : js::get (a, "title").toString().toLowerCase();
        return "? " + r.say.substring (0, 90);
    };
    // what is asked for, and what its name has to contain
    struct Ask { const char* words; const char* name; };
    const Ask plain[] {
        { "make a drill beat with equations", "drill" }, { "can you make me a house beat using only math?", "house" }, { "create a lofi beat in the graph", "lo-fi" }, { "give me some techno made out of formulas", "techno" },
        { "i want a jersey club beat made with math", "jersey" }, { "cook up a sad trap beat with equations", "trap" }, { "make a beat like travis scott with equations", "travis" }, { "use math to make a reggaeton beat", "reggaeton" },
        { "using equations make a dnb beat", "drum" }, { "make drill with equations", "drill" }, { "phonk but with math", "phonk" }, { "graph a house beat", "house" }, { "make me a beat with the graph maker thats synthwave", "synthwave" },
        { "write equations for a uk garage beat", "garage" }, { "make equations that sound like a trap beat", "trap" }, { "mathematical techno beat", "techno" }, { "make a hardtekk beat with math", "hardtekk" }, { "a afrobeats beat with formulas please", "afro" },
        { "make a drill beat with equasions", "drill" }, { "make a trap beat with mathmatical equations", "trap" }, { "can u do a disco song in the graph", "disco" }, { "generate a rage beat from equations", "rage" }, { "make a 150 bpm techno beat with math", "techno" },
        { "make a beat with equations", "beat" }, { "make a song out of math", "beat" }, { "make music with equations", "beat" }, { "surprise me with a beat in the graph", "beat" }, { "make something cool with equations", "beat" }, { "make a random beat with math", "beat" },
        { "make a chill beat with equations", "beat" }, { "make a hard beat using formulas", "beat" } };
    for (auto& a : plain)
    {
        const auto got = titled (a.words, demo, false);
        CAPTURE (a.words, got);
        CHECK (! got.startsWith ("?"));
        CHECK (got.contains (a.name));
        CHECK (got.contains ("beat"));
    }
    // with the Graph in front it goes without saying
    const Ask open[] { { "make a beat", "beat" }, { "make a drill beat", "drill" }, { "make me a house beat", "house" }, { "trap beat", "trap" }, { "drake type beat", "drake" }, { "make a beat like daft punk", "daft" }, { "something like kaytranada", "kaytranada" }, { "make a techno beat at 140 bpm", "techno" },
                       { "can you make a sad beat?", "beat" }, { "give me a groovy beat", "beat" }, { "make a melodic techno loop", "techno" } };
    for (auto& a : open)
    {
        const auto got = titled (a.words, demo, true);
        CAPTURE (a.words, got);
        CHECK (! got.startsWith ("?"));
        CHECK (got.contains (a.name));
    }
    // no style named: many different ones, hardly ever the same twice
    std::set<juce::String> kinds;
    auto S = demo;
    juce::String before;
    for (int i = 0; i < 30; ++i)
    {
        const auto r = ask ("make a beat with equations", S, false);
        js::set (S, "graph", Sheet::from (r.actions.getLast()).toVar());
        const auto now = js::get (js::get (S, "graph"), "title").toString();
        CHECK (now != before);
        CHECK (now != "Hardtekk beat");
        before = now;
        kinds.insert (now);
    }
    CHECK (kinds.size() >= 10);

    // going on from there
    const auto does = [&] (const juce::String& words)
    {
        const auto r = ask (words, S, true);
        CAPTURE (words, r.say);
        REQUIRE (! r.actions.isEmpty());
        REQUIRE (js::get (r.actions.getLast(), "do").toString() == "graph");
        const auto s = Sheet::from (r.actions.getLast());
        js::set (S, "graph", s.toVar());
        return s;
    };
    auto s = does ("make a uk drill beat");
    const auto first = s.toVar();
    auto again = does ("another one");
    CHECK (again.title.containsIgnoreCase ("drill"));
    CHECK (js::toJson (again.toVar()) != js::toJson (first));
    const auto melody = again.lines.back().y;
    s = does ("turn it into house");
    CHECK (s.title.containsIgnoreCase ("house"));
    CHECK (s.lines.back().y == melody);
    s = does ("make this a phonk beat");
    CHECK (s.title.containsIgnoreCase ("phonk"));
    for (auto* mood : { "make it sadder", "make it happier", "make it darker", "make it more chill", "make it calmer", "make it angrier", "make it sound more epic", "make it harder", "make it dreamy" })
    {
        const auto now = does (mood); // (its melody, not another beat)
        CAPTURE (mood);
        CHECK (now.title == s.title);
        CHECK (now.lines.size() == s.lines.size());
        CHECK (now.lines[0].y == s.lines[0].y);
    }
    const auto lines = s.lines.size();
    s = does ("remove the chords");
    CHECK (s.lines.size() == lines - 3);
    CHECK (does ("make the melody sadder").lines.size() == lines - 3);
    s = does ("make a sad melody with equations");
    js::set (S, "graph", juce::var());
    s = does ("make a dreamy melody");
    CHECK (s.lines.size() == 1);
    s = does ("add trap drums");
    CHECK (s.lines.size() >= 4);
    CHECK (s.lines[1].name == "Kick");
    s = does ("rename it to night ride");
    CHECK (s.title == "night ride");
    // faster: all of it
    const auto r = ask ("make the beat faster", S, true);
    REQUIRE (r.actions.size() == 1);
    CHECK (js::get (r.actions[0], "do").toString() == "tempo");
    // nothing left
    for (auto* words : { "clear the graph", "delete all the equations", "clear everything in the graph", "start over in the graph", "remove all lines from the graph" })
        CHECK (titled (words, S, false) == "cleared");
    CHECK (titled ("clear it", S, true) == "cleared");
    CHECK (titled ("remove all lines", S, true) == "cleared");
    // an empty song takes the beat's tempo and key
    auto none = demo;
    for (auto& p : *js::get (none, "patterns").getArray())
        js::set (p, "data", js::object());
    const auto t = ask ("make a drill beat in F minor with equations", none, false);
    juce::StringArray dos;
    for (auto& a : t.actions)
        dos.add (js::get (a, "do").toString());
    CHECK (dos.joinIntoString (" ") == "tempo scale graph");
    // and these are still about the rest of Beatbench
    for (auto* words : { "make a trap beat", "make a beat", "another one", "drake type beat", "clear the channel rack", "make the beat faster" })
        for (auto& a : ask (words, demo, false).actions)
            CHECK (js::get (a, "do").toString() != "graph");
}
