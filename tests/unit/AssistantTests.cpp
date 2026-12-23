#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "assistant/Lesson.h"
#include "assistant/Prompt.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <iostream>

using namespace bb;

namespace
{
juce::var parse (const char* json) { return juce::JSON::parse (juce::String (json)); }
} // namespace

TEST_CASE ("Assistant: the reply is split into words and actions", "[assistant]")
{
    const auto s = assistant::split ("Here you go.\n```actions\n[{\"do\":\"tempo\",\"bpm\":90},]\n```\nthanks");
    CHECK (s.say == "Here you go.");
    CHECK (s.hasActions);
    const auto acts = assistant::parseActs (s.raw);
    REQUIRE (acts.size() == 1);
    CHECK (js::get (acts[0], "do").toString() == "tempo");
    CHECK (assistant::split ("Still typing ``").say == "Still typing");
    CHECK (assistant::parseActs ("{\"actions\":[{\"do\":\"play\"}]}").size() == 1);
    CHECK (assistant::parseActs ("{\"do\":\"stop\"}").size() == 1);
    CHECK (assistant::parseActs ("not json").isEmpty());
    CHECK (assistant::researchCue ("a beat inspired by Daft Punk"));
    CHECK (assistant::researchCue ("drums like \"Around the World\""));
    CHECK_FALSE (assistant::researchCue ("where is the mixer?"));
    CHECK (assistant::tierFor ("make a trap beat", false) == "default");
    CHECK (assistant::tierFor ("where is the mixer?", false) == "quick");
}

TEST_CASE ("Assistant: the prompt has the rules, the catalogue and the project", "[assistant]")
{
    const auto r = assistant::rules();
    CHECK (r.contains ("You are the assistant built into Beatbench"));
    CHECK_FALSE (r.contains ("{{"));
    CHECK (r.contains ("Kicks: "));
    CHECK_FALSE (r.contains ("runs in the browser"));
    model::ProjectState st;
    st.setProject (model::demo());
    const auto msgs = assistant::buildInput ("make a trap beat", "", { { "user", "hi" }, { "assistant", "hello" }, { "user", "make a trap beat" } }, "short", st.project(), {});
    REQUIRE (msgs.size() == 4);
    CHECK (msgs.front().content == r);
    CHECK (msgs.back().content.startsWith ("ANSWER LENGTH: the user wants short answers"));
    CHECK (msgs.back().content.contains ("PROJECT RIGHT NOW:\n{"));
    CHECK (msgs.back().content.endsWith ("USER MESSAGE:\nmake a trap beat"));
    const auto sum = assistant::summary (st.project(), {});
    CHECK (js::get (sum, "channels").getArray()->size() == js::get (st.project(), "channels").getArray()->size());
    CHECK (js::get (sum, "autoSidechain").toString() == "off");
}

TEST_CASE ("Assistant: 'make a trap beat' with no provider makes one, and Undo takes it back", "[assistant]")
{
    model::ProjectState st;
    st.setProject (model::demo());
    const int pats = js::get (st.project(), "patterns").getArray()->size();
    const auto bpm0 = js::toNumber (st.project(), "bpm");
    juce::Random rnd (1);
    const auto reply = assistant::local ("make a trap beat", st.project(), rnd);
    CHECK (reply.say.contains ("groove (trap"));
    juce::StringArray opened;
    assistant::Hooks hooks;
    hooks.openWindow = [&] (const juce::String& w) { opened.add (w); };
    const auto r = assistant::run (st, reply.actions, hooks);
    CHECK (r.errors.isEmpty());
    CHECK (r.before.isNotEmpty());
    CHECK (opened.contains ("rack"));
    CHECK (js::get (st.project(), "patterns").getArray()->size() == pats + 1);
    const auto p = model::curPat (st.project());
    CHECK (js::get (p, "name").toString().containsIgnoreCase ("trap"));
    // the kick has hits in the new pattern
    const auto kick = model::findCh (st.project(), "kick");
    REQUIRE (js::truthy (kick));
    const auto steps = js::get (js::get (js::get (p, "data"), js::get (kick, "id").toString()), "steps");
    int hits = 0;
    for (auto& v : *steps.getArray())
        hits += js::toNumber (v) > 0 ? 1 : 0;
    CHECK (hits > 0);
    // the reply's own Undo: the project as it was
    st.restore (r.before);
    CHECK (js::get (st.project(), "patterns").getArray()->size() == pats);
    CHECK (js::toNumber (st.project(), "bpm") == bpm0);
}

TEST_CASE ("Assistant: 'where is the mixer?' with no provider gives a tour", "[assistant]")
{
    model::ProjectState st;
    st.setProject (model::demo());
    juce::Random rnd (2);
    const auto reply = assistant::local ("where is the mixer?", st.project(), rnd);
    CHECK (reply.say.contains ("mixer (F9)"));
    assistant::Hooks hooks;
    const auto r = assistant::run (st, reply.actions, hooks);
    REQUIRE (r.guide.size() == 3);
    CHECK (js::get (r.guide[0], "target").toString() == "btn-mix");
    CHECK (r.before.isEmpty()); // nothing changed
}

TEST_CASE ("Assistant: actions from a model change the project", "[assistant]")
{
    model::ProjectState st;
    st.setProject (model::demo());
    assistant::Hooks hooks;
    const auto acts = parse (R"([
        {"do":"newPattern","name":"Verse","length":32},
        {"do":"notes","channel":"Keys: Mellow EP","notes":[["A3",0,8,0.8],["C4",0,8],["E4",8,8,0.7,2]]},
        {"do":"mix","channel":"Mellow","vol":0.5,"eq":{"low":-3}},
        {"do":"place","track":2,"bar":3,"repeat":2},
        {"do":"automate","channel":"master","points":[[1,0.2],[5,1]]},
        {"do":"loop","from":3,"to":7},
        {"do":"scale","key":"A","scale":"minor"},
        {"do":"swing","amount":0.3},
        {"do":"nonsense"},
        {"do":"tempo","bpm":999}
    ])");
    const auto r = assistant::run (st, *acts.getArray(), hooks);
    INFO (r.errors.joinIntoString ("; ").toStdString());
    CHECK (r.errors.size() == 2); // the unknown action and the tempo
    auto& S = st.project();
    const auto p = model::findPat (S, "Verse");
    REQUIRE (js::truthy (p));
    CHECK (js::toNumber (p, "len") == 32);
    const auto c = model::findCh (S, "Mellow EP");
    REQUIRE (js::truthy (c));
    CHECK (js::toNumber (c, "vol") == .5);
    CHECK (js::toNumber (js::get (c, "eq")[0]) == -3);
    const auto notes = js::get (js::get (js::get (p, "data"), js::get (c, "id").toString()), "notes");
    REQUIRE (notes.getArray()->size() == 3);
    CHECK (js::toNumber (notes[2], "b") == 2);
    CHECK (js::toNumber (notes[1], "v") == .8);
    int placed = 0;
    for (auto& k : *js::get (S, "clips").getArray())
        placed += js::get (k, "p") == js::get (p, "id") ? 1 : 0;
    CHECK (placed == 2);
    CHECK (js::toNumber (js::get (S, "loop"), "a") == 32);
    CHECK (js::get (S, "scale").toString() == "minor");
    CHECK (js::toNumber (S, "key") == 9);
    CHECK (js::toNumber (S, "swing") == .3);
    // one undo step for the whole reply
    REQUIRE (st.undo());
    CHECK_FALSE (js::truthy (model::findPat (S, "Verse")));
}

namespace
{
// what the helper does with a message on the demo project (kick, clap, hat, open hat, bass, pad, lead)
struct Told
{
    model::ProjectState st;
    juce::String say;
    juce::StringArray done, errors, kinds;
    juce::Array<juce::var> guide;
    juce::var ch (const char* name) { return model::findCh (st.project(), name); }
    double value (const char* name, const char* key) { return js::toNumber (ch (name), key); }
    juce::String steps (const char* name)
    {
        juce::String s;
        if (const auto* a = js::get (js::get (js::get (model::curPat (st.project()), "data"), js::get (ch (name), "id").toString()), "steps").getArray())
            for (auto& v : *a)
                s << (js::toNumber (v) > 0 ? "x" : "-");
        return s;
    }
    int notes (const juce::String& type)
    {
        for (auto& c : *js::get (st.project(), "channels").getArray())
            if (js::get (c, "type").toString() == type)
                return js::get (js::get (js::get (model::curPat (st.project()), "data"), js::get (c, "id").toString()), "notes").size();
        return 0;
    }
};
std::unique_ptr<Told> tell (const juce::String& text, int seed = 3)
{
    auto t = std::make_unique<Told>();
    t->st.setProject (model::demo());
    juce::Random rnd (seed);
    const auto r = assistant::local (text, t->st.project(), rnd);
    t->say = r.say;
    for (auto& a : r.actions)
        t->kinds.addIfNotAlreadyThere (js::get (a, "do").toString());
    assistant::Hooks hooks;
    hooks.setMetronome = [] (bool) {};
    const auto x = assistant::run (t->st, r.actions, hooks);
    t->done = x.done;
    t->errors = x.errors;
    t->guide = x.guide;
    return t;
}
} // namespace

TEST_CASE ("The built-in helper changes the mix in plain words", "[assistant][helper]")
{
    CHECK (js::truthy (js::get (tell ("mute the kick")->ch ("kick"), "mute")));
    {
        auto t = tell ("Hey, can you please mute the kick and the clap?");
        CHECK (js::truthy (js::get (t->ch ("kick"), "mute")));
        CHECK (js::truthy (js::get (t->ch ("clap"), "mute")));
        CHECK_FALSE (js::truthy (js::get (t->ch ("bass"), "mute")));
    }
    const auto base = tell ("hello");
    const auto was = [&] (const char* c, const char* k) { return base->value (c, k); };
    CHECK (tell ("the bass is too loud")->value ("bass", "vol") < was ("bass", "vol") - .05);
    CHECK (tell ("I can't hear the lead")->value ("lead", "vol") > was ("lead", "vol") + .05);
    CHECK (tell ("turn the pad down a bit")->value ("pad", "vol") > tell ("turn the pad down a lot")->value ("pad", "vol"));
    CHECK (tell ("set the clap volume to 40%")->value ("clap", "vol") == Catch::Approx (.4));
    CHECK (tell ("more reverb on the lead")->value ("lead", "rev") > was ("lead", "rev") + .1);
    CHECK (tell ("no reverb on the pad")->value ("pad", "rev") == 0);
    CHECK (tell ("add some delay to the clap")->value ("clap", "dly") > .1);
    CHECK (tell ("distort the bass")->value ("bass", "drv") > .1);
    CHECK (tell ("make the pad wider")->value ("pad", "wid") > .1);
    CHECK (tell ("pan the hats left")->value ("hat", "pan") < -.3);
    CHECK (tell ("make the pad darker")->value ("pad", "tone") < was ("pad", "tone") - .1);
    CHECK (tell ("tune the lead up an octave")->value ("lead", "tune") == 12);
    CHECK (tell ("pitch the bass down 3 semitones")->value ("bass", "tune") == -3);
    CHECK (js::toNumber (js::get (tell ("the bass sounds muddy")->ch ("bass"), "eq")[0]) < 0);
    CHECK (js::toNumber (js::get (tell ("more low end on the kick")->ch ("kick"), "eq")[0]) > 0);
    CHECK (js::toNumber (tell ("make the whole song louder")->st.project(), "master") > js::toNumber (base->st.project(), "master"));
    CHECK (js::truthy (js::get (tell ("sidechain the bass to the kick")->ch ("bass"), "duck")));
    CHECK (tell ("make the bass slide")->value ("bass", "glide") > 0);
    {
        // "it" is what was named before
        auto t = tell ("turn up the clap, pan it right and give it more reverb");
        CHECK (t->value ("clap", "vol") > was ("clap", "vol"));
        CHECK (t->value ("clap", "pan") > .3);
        CHECK (t->value ("clap", "rev") > was ("clap", "rev"));
        CHECK (t->errors.isEmpty());
    }
    CHECK (tell ("bass at 50%")->value ("bass", "vol") == Catch::Approx (.5));
    CHECK (js::truthy (js::get (tell ("turn off the hats")->ch ("hat"), "mute")));
    CHECK (tell ("mute the trombone")->say.contains ("no "));
}

TEST_CASE ("The built-in helper adds, swaps, renames and removes sounds", "[assistant][helper]")
{
    const auto count = [] (Told& t) { return js::get (t.st.project(), "channels").size(); };
    const int n = count (*tell ("hello"));
    {
        auto t = tell ("add a real violin");
        CHECK (count (*t) == n + 1);
        CHECK (js::get (js::get (t->st.project(), "channels")[n], "type").toString().startsWith ("real-"));
        CHECK (js::get (js::get (t->st.project(), "channels")[n], "name").toString().containsIgnoreCase ("violin"));
    }
    CHECK (count (*tell ("give me a trumpet")) == n + 1);
    CHECK (count (*tell ("I want an 808")) == n + 1);
    CHECK (count (*tell ("remove the pad")) == n - 1);
    CHECK (js::get (tell ("change the lead to a flute")->ch ("lead"), "type").toString() != "lead");
    CHECK (js::truthy (tell ("rename the lead to Hook Line")->ch ("Hook Line")));
    CHECK (js::get (model::curPat (tell ("call this pattern Chorus")->st.project()), "name").toString() == "Chorus");
    CHECK (js::get (tell ("new pattern called Drop")->st.project(), "patterns").size() == js::get (tell ("hello")->st.project(), "patterns").size() + 1);
    CHECK (tell ("clear the kick")->steps ("kick").containsOnly ("-"));
    CHECK (js::get (tell ("clear the playlist")->st.project(), "clips").size() == 0);
    CHECK (js::get (tell ("put this pattern in the song 3 times")->st.project(), "clips").size() == js::get (tell ("hello")->st.project(), "clips").size() + 3);
    CHECK (count (*tell ("add a kick drum")) == n + 1); // (one drum, not a drum beat)
    CHECK (js::get (tell ("copy this pattern")->st.project(), "patterns").size() == 5);
    CHECK (js::get (tell ("delete the pattern")->st.project(), "patterns").size() == 3);
    CHECK (js::get (model::curPat (tell ("go to pattern 2")->st.project()), "name").toString() == "Bass line");
    CHECK (js::toNumber (tell ("go to bar 9")->st.project(), "start") == 8);
    CHECK (tell ("delete everything")->done.isEmpty());
    CHECK (js::truthy (tell ("name the lead Hook")->ch ("Hook")));
    CHECK (count (*tell ("drop the bass an octave")) == n);
    CHECK (js::get (js::get (tell ("add an acoustic guitar")->st.project(), "channels")[n], "name").toString().containsIgnoreCase ("guitar"));
    {
        // twice as long: what was in it is repeated
        auto t = tell ("make this pattern longer");
        const auto was = tell ("hello")->steps ("kick"), now = t->steps ("kick");
        CHECK (now.length() == was.length() * 2);
        CHECK (now == was + was);
    }
    CHECK (tell ("add a glorbnox")->say.contains ("couldn't find"));
}

TEST_CASE ("The built-in helper places drum hits", "[assistant][helper]")
{
    CHECK (tell ("kick on every beat")->steps ("kick").startsWith ("x---x---x---x---"));
    CHECK (tell ("put the clap on 2 and 4")->steps ("clap").startsWith ("----x-------x---"));
    CHECK (tell ("hats on the offbeats")->steps ("hat").startsWith ("--x---x---x---x-"));
    CHECK (tell ("hi hats on every step")->steps ("hat").startsWith ("xxxxxxxxxxxxxxxx"));
    CHECK (tell ("kick on steps 1, 4, 7 and 11")->steps ("kick").startsWith ("x--x--x---x-----"));
    CHECK (tell ("four on the floor")->steps ("kick").startsWith ("x---x---x---x---"));
    {
        auto t = tell ("put a snare on beat 3");
        CHECK (t->steps ("snare").startsWith ("--------x-------"));
        CHECK (t->steps ("kick") == tell ("hello")->steps ("kick"));
    }
    {
        auto t = tell ("snare on 2 and 4 and kick on every beat"); // (the demo has no snare)
        CHECK (t->steps ("snare").startsWith ("----x-------x---"));
        CHECK (t->steps ("kick").startsWith ("x---x---x---x---"));
    }
}

TEST_CASE ("The built-in helper writes music", "[assistant][helper]")
{
    for (auto* genre : { "drill", "phonk", "uk garage", "disco", "funk", "rock", "r&b", "synthwave", "amapiano", "jersey club", "drum and bass", "lofi", "techno", "hyperpop", "jazz", "reggae", "bossa nova" })
    {
        INFO (genre);
        auto t = tell (juce::String ("make a ") + genre + " beat");
        CHECK (t->errors.isEmpty());
        CHECK (t->done.joinIntoString (" ").contains ("New pattern"));
        CHECK (t->kinds.contains ("steps"));
        CHECK_FALSE (t->kinds.contains ("notes"));
    }
    {
        auto t = tell ("chords Am F C G");
        CHECK (t->say.contains (juce::String (juce::CharPointer_UTF8 ("Am \xe2\x80\x93 F \xe2\x80\x93 C \xe2\x80\x93 G"))));
        CHECK (t->notes ("pad") == 12);
    }
    CHECK (tell ("a ii V I progression in C major")->say.contains (juce::String (juce::CharPointer_UTF8 ("Dm \xe2\x80\x93 G \xe2\x80\x93 C"))));
    CHECK (tell ("jazzy chords in D minor")->say.contains ("7"));
    CHECK (tell ("happy chords")->say.contains ("major"));
    CHECK (tell ("write a sad melody on piano")->notes ("real-grand") > 2);
    CHECK (tell ("make a melody on flute")->errors.isEmpty());
    CHECK (tell ("write a bass line")->notes ("bass") > 4);
    CHECK (tell ("make an arp in A minor")->notes ("pluck") == 32);
    {
        auto t = tell ("make a house beat with chords and a bass line");
        CHECK (t->notes ("pad") > 5);
        CHECK (t->notes ("bass") > 4);
        CHECK (t->notes ("lead") == 0);
        CHECK (t->steps ("kick").contains ("x"));
        CHECK (js::toNumber (t->st.project(), "bpm") == 124);
    }
    {
        auto t = tell ("make me something");
        CHECK (t->notes ("lead") > 2);
        CHECK (t->notes ("bass") > 2);
        CHECK (t->steps ("kick").length() == 32);
    }
    {
        auto t = tell ("make a song");
        CHECK (t->errors.isEmpty());
        CHECK (js::get (t->st.project(), "clips").size() > 20);
        CHECK (js::get (t->st.project(), "mode").toString() == "song");
    }
    {
        auto t = tell ("make a trap beat and add a flute then make it quieter");
        CHECK (t->kinds.contains ("steps"));
        CHECK (t->kinds.contains ("addChannel"));
        CHECK (t->errors.isEmpty());
    }
    {
        // "another one" writes the same kind of thing again
        tell ("make a drill beat");
        CHECK (tell ("another one")->say.contains ("drill"));
    }
    CHECK (tell ("make a beat like metro boomin")->say.startsWith ("I can't look up"));
}

TEST_CASE ("The built-in helper sets the tempo, key, swing, loop and playback", "[assistant][helper]")
{
    const auto bpm = [] (const char* text) { return js::toNumber (tell (text)->st.project(), "bpm"); };
    const double was = bpm ("hello");
    CHECK (bpm ("tempo 140") == 140);
    CHECK (bpm ("it's too slow") > was);
    CHECK (js::toNumber (tell ("c minor")->st.project(), "key") == 0);
    CHECK (bpm ("set the bpm to 92") == 92);
    CHECK (bpm ("faster") == was + 10);
    CHECK (bpm ("slow it down a bit") == was - 5);
    CHECK (bpm ("half time") == std::round (was / 2 * 10) / 10);
    {
        auto t = tell ("set the key to F# minor");
        CHECK (js::toNumber (t->st.project(), "key") == 6);
        CHECK (js::get (t->st.project(), "scale").toString() == "minor");
    }
    CHECK (js::toNumber (tell ("more swing")->st.project(), "swing") > js::toNumber (tell ("hello")->st.project(), "swing"));
    {
        const auto lp = js::get (tell ("loop bars 5 to 8")->st.project(), "loop");
        CHECK (js::toNumber (lp, "a") == 64);
        CHECK (js::toNumber (lp, "b") == 128);
    }
    CHECK (tell ("play the song")->kinds == juce::StringArray { "mode", "play" });
    CHECK (tell ("stop")->kinds == juce::StringArray { "stop" });
    CHECK (tell ("undo that")->kinds == juce::StringArray { "undo" });
    CHECK (tell ("turn on the metronome")->kinds == juce::StringArray { "metronome" });
    CHECK (js::get (tell ("fade out at the end")->st.project(), "autos").size() == js::get (tell ("hello")->st.project(), "autos").size() + 1);
}

TEST_CASE ("The built-in helper answers questions and forgives spelling", "[assistant][helper]")
{
    CHECK (tell ("what's the tempo?")->say.contains ("BPM"));
    CHECK (tell ("what key is this song in?")->say.contains ("key"));
    CHECK (tell ("what channels do I have")->say.contains ("7 channels"));
    CHECK (tell ("how long is my song")->say.contains ("bars"));
    CHECK (tell ("what flutes do you have?")->say.contains ("Flute"));
    CHECK (tell ("what is sidechain?")->say.startsWith ("Sidechain dips"));
    CHECK (tell ("explain reverb")->say.startsWith ("Reverb is"));
    CHECK (tell ("what notes are in C minor?")->say.contains ("C, D, D#, F, G, G#, A#"));
    CHECK (tell ("what chords go with a minor")->say.contains ("Am, Bdim, C, Dm, Em, F, G"));
    CHECK (tell ("what tempo is house?")->say.contains ("124"));
    CHECK (tell ("why is my mix so muddy")->say.startsWith ("Mud is"));
    CHECK (tell ("what should I add next?")->say.isNotEmpty());
    CHECK (tell ("what can you do")->say.contains ("**Mix:**"));
    CHECK (tell ("thanks")->say.startsWith ("You're welcome"));
    // tours still answer where and how
    for (auto* q : { "where is the piano roll?", "how do I export my song?", "how do i record vocals", "show me around", "where do I change the velocity" })
    {
        INFO (q);
        CHECK (tell (q)->guide.size() > 0);
    }
    // questions and answers never change the project
    for (auto* q : { "how do I make the bass louder?", "what is a kick", "where is the reverb", "why is the kick so quiet", "is my mix too loud", "are the drums too quiet?", "what key should I use" })
    {
        INFO (q);
        CHECK (tell (q)->done.isEmpty());
    }
    CHECK (js::truthy (js::get (tell ("mtue the kick")->ch ("kick"), "mute")));
    CHECK (tell ("more revreb on the lead")->value ("lead", "rev") > .25);
    CHECK (tell ("make a tecno beat")->say.contains ("techno"));
    CHECK (tell ("wirte a melodie")->kinds.contains ("notes"));
    // what it doesn't know, it says
    auto t = tell ("what is the capital of france");
    CHECK (t->say.startsWith ("I didn't understand"));
    CHECK (t->done.isEmpty());
}

// prints what the helper does with each line of the file in BB_HELPER_LINES (not part of the normal run)
TEST_CASE ("Helper replies, printed", "[.helperlines]")
{
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_HELPER_LINES", {})).readLines (lines);
    for (auto& l : lines)
        if (l.isNotEmpty())
        {
            const auto t = tell (l);
            std::cout << "> " << l << "\n   " << t->say.replace ("\n", " ").substring (0, 170) << "\n   [" << t->done.joinIntoString (" | ").substring (0, 200) << "]"
                      << (t->errors.isEmpty() ? juce::String() : " ERRORS " + t->errors.joinIntoString (" | ")) << (t->guide.isEmpty() ? "" : " guide") << "\n";
        }
}

TEST_CASE ("Tutorial: every genre's example does every part, and nothing is done before it", "[assistant][lesson]")
{
    for (auto& g : assistant::lessonGenres())
    {
        INFO (g.id.toStdString());
        const auto L = assistant::makeLesson (g.id);
        REQUIRE (L.genre == g.id);
        CHECK (L.steps.size() >= 11);
        model::ProjectState st;
        st.setProject (model::blank (16, 120));
        assistant::LessonUi ui;
        assistant::Hooks hooks;
        hooks.openWindow = [&ui] (const juce::String& w) { ui.open.insert (w); };
        hooks.play = [&ui] { ui.playing = true; };
        for (auto& step : L.steps)
        {
            INFO (step.title.toStdString());
            ui.playing = false;
            CHECK (step.why.isNotEmpty());
            assistant::LessonProgress p;
            p.begin (step, st.project());
            for (size_t i = 0; i < step.parts.size(); ++i)
            {
                const auto& part = step.parts[i];
                INFO (part.text.toStdString());
                p.update (step, st.project(), ui);
                if (part.choice)
                    CHECK_FALSE (p.isDone (i)); // (choosing a sound is always asked)
                if (part.target)
                    CHECK (part.target (st.project()).isNotEmpty());
                if (! p.isDone (i) && part.example)
                {
                    const auto r = assistant::run (st, part.example (st.project()), hooks);
                    INFO (r.errors.joinIntoString ("; ").toStdString());
                    CHECK (r.errors.isEmpty());
                    p.update (step, st.project(), ui);
                    if (part.choice || ! part.done)
                        while (! p.isDone (i))
                            p.tick (i);
                    CHECK (p.isDone (i));
                }
                else if (! p.isDone (i))
                    p.tick (i);
            }
            CHECK (p.complete());
        }
        // a song came of it: an intro without drums, then the beat
        CHECK (js::get (st.project(), "patterns").size() >= 2);
        CHECK (js::get (st.project(), "clips").size() >= 6);
        CHECK (js::get (st.project(), "mode").toString() == "song");
        for (auto& c : *js::get (st.project(), "channels").getArray())
            CHECK (model::SoundCatalog::builtIn().contains (js::get (c, "type").toString()));
    }
}

TEST_CASE ("Tutorial: the drum kinds don't tick each other off, and a sound of your own counts", "[assistant][lesson]")
{
    // UK garage has a clap and a rim: placing the clap leaves the rim to do
    const auto L = assistant::makeLesson ("ukg");
    model::ProjectState st;
    st.setProject (model::blank (32, 130));
    assistant::Hooks hooks;
    assistant::run (st, { js::obj ({ { "do", "steps" }, { "channel", "clap" }, { "steps", "----x-------x---" } }) }, hooks);
    for (auto& s : L.steps)
        if (s.title == "Add the clap" || s.title == "Add the rim")
        {
            assistant::LessonProgress p;
            p.begin (s, st.project());
            p.update (s, st.project(), {});
            CHECK (p.complete() == (s.title == "Add the clap"));
        }
}

TEST_CASE ("Tutorial: what starts it, and what doesn't", "[assistant][lesson]")
{
    juce::Random rnd (4);
    const auto S = model::demo();
    const auto genre = [&] (const char* q) -> juce::String
    {
        const auto r = assistant::local (q, S, rnd);
        for (auto& a : r.actions)
            if (js::get (a, "do").toString() == "lesson")
                return "[" + js::get (a, "genre").toString() + "]";
        return {};
    };
    CHECK (genre ("teach me how to make a drill beat") == "[drill]");
    CHECK (genre ("how do I make a house beat?") == "[house]");
    CHECK (genre ("show me step by step how to make lofi") == "[lofi]");
    CHECK (genre ("I want to learn to make drum and bass") == "[dnb]");
    CHECK (genre ("tutorial") == "[]");
    CHECK (genre ("UK garage") == "[ukg]"); // the answer to "which genre?"
    CHECK (genre ("teach me to make a beat") == "[]");
    CHECK (genre ("continue the tutorial") == "[continue]");
    CHECK (genre ("stop the tutorial") == "[stop]");
    CHECK (genre ("hyperpop tutorial") == "[hyperpop]");
    CHECK (genre ("make a trap beat").isEmpty());
    CHECK (genre ("what is sidechain?").isEmpty());
    CHECK (genre ("how do I make a bass line?").isEmpty());
    CHECK (genre ("how do I make the song louder?").isEmpty());
    CHECK (genre ("how do I export my song?").isEmpty());
    CHECK (genre ("show me around").isEmpty());
}

TEST_CASE ("Layering, a fuller sound and a polish", "[assistant][layer]")
{
    model::ProjectState st;
    st.setProject (model::blank (16, 120));
    juce::Random rnd (4);
    assistant::Hooks hooks;
    const auto say = [&] (const char* q) { const auto r = assistant::local (q, st.project(), rnd); return assistant::run (st, r.actions, hooks); };
    REQUIRE (say ("add a piano").errors.isEmpty());
    auto piano = model::chan (st.project(), js::get (st.project(), "sel"));
    const auto id = js::get (piano, "id").toString();
    assistant::run (st, { js::obj ({ { "do", "notes" }, { "channel", id }, { "notes", juce::Array<juce::var> { juce::Array<juce::var> { 60, 0, 4, .8 }, juce::Array<juce::var> { 90, 4, 4, .8 } } } }) }, hooks);
    const int before = js::get (st.project(), "channels").size();
    const auto r = say ("layer the piano with strings an octave up");
    CHECK (r.errors.isEmpty());
    REQUIRE (js::get (st.project(), "channels").size() == before + 1);
    const auto layer = model::chan (st.project(), js::get (st.project(), "sel"));
    CHECK (model::SoundCatalog::builtIn().find (js::get (layer, "type").toString())->cat == "Strings & Brass");
    const auto ns = js::get (model::cell (model::curPat (st.project()), js::get (layer, "id").toString()), "notes");
    REQUIRE (ns.size() == 2);
    CHECK (js::toNumber (js::get (ns[0], "p")) == 72);
    CHECK (js::toNumber (js::get (ns[1], "p")) == 90); // an octave up would be off the piano roll
    CHECK (js::toNumber (js::get (layer, "vol")) < js::toNumber (js::get (model::chan (st.project(), id), "vol")));

    const auto p = say ("make it sound professional");
    CHECK (p.errors.isEmpty());
    CHECK (js::toNumber (js::get (model::chan (st.project(), id), "eq")[0]) <= -7);
    CHECK (js::get (js::get (st.project(), "clip"), "mode").toString() == "soft");
    const int n = js::get (st.project(), "channels").size();
    CHECK (say ("make it fuller").errors.isEmpty());
    CHECK (js::get (st.project(), "channels").size() == n + 1);
    REQUIRE (st.undo());
    CHECK (js::get (st.project(), "channels").size() == n);
}

TEST_CASE ("Assistant: the automatic sidechain is switched where the engine reads it", "[assistant][sidechain]")
{
    model::ProjectState st;
    st.setProject (model::blank (16, 120));
    assistant::Hooks hooks;
    CHECK_FALSE (js::truthy (js::get (model::ascOf (st.project()), "on")));
    const auto r = assistant::run (st, { js::obj ({ { "do", "autoSidechain" }, { "on", true }, { "depth", .4 } }) }, hooks);
    CHECK (r.errors.isEmpty());
    CHECK (js::truthy (js::get (model::ascOf (st.project()), "on")));
    CHECK (js::toNumber (js::get (model::ascOf (st.project()), "amt")) == Catch::Approx (.4));
    CHECK_FALSE (js::has (st.project(), "on"));
    assistant::run (st, { js::obj ({ { "do", "autoSidechain" }, { "on", false } }) }, hooks);
    CHECK_FALSE (js::truthy (js::get (model::ascOf (st.project()), "on")));
}

TEST_CASE ("The built-in helper starts and finishes a beat battle", "[assistant][helper]")
{
    const auto what = [] (const char* text)
    {
        model::ProjectState st;
        st.setProject (model::demo());
        juce::Random rnd (1);
        juce::String got;
        for (auto& a : assistant::local (text, st.project(), rnd).actions)
            if (js::get (a, "do").toString() == "battle")
                got << js::get (a, "what").toString();
        return got;
    };
    CHECK (what ("start a beat battle") == "start");
    CHECK (what ("let's do a beatbattle") == "start");
    CHECK (what ("I'm done with the battle") == "finish");
    CHECK (what ("finish the beat battle") == "finish");
    CHECK (what ("import the battle kit") == "import");
    CHECK (what ("add all the battle sounds") == "add");
    CHECK (what ("how do beat battles work?").isEmpty());
    CHECK (tell ("how do beat battles work?")->guide.size() == 1);
    CHECK (what ("make a trap beat").isEmpty());
}
