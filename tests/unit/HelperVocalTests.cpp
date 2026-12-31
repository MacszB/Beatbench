#include "assistant/HelperVocals.h"
#include "assistant/HelperWords.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "model/SoundLibrary.h"
#include "vocals/AiVocal.h"

#include <catch2/catch_test_macros.hpp>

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
        return r.actions.isEmpty() ? juce::String() : bb::js::get (r.actions[0], "do").toString() + " " + bb::js::get (r.actions[0], "example").toString() + bb::js::get (r.actions[0], "window").toString();
    };
    CHECK (first ("make a hardtekk beat using only math") == "graph Hardtekk");
    CHECK (first ("create a phonk song with equations") == "graph Phonk");
    CHECK (first ("make a trap beat out of formulas") == "graph Trap");
    CHECK (first ("open the graph") == "open graph");
    CHECK (first ("open the musical graph") == "open graph");
    CHECK (first ("make a trap beat") != "graph Trap");
    CHECK (first ("make a math rock beat").startsWith ("graph") == false);
}
