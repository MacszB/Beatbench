#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "assistant/HelperCommands.h"
#include "assistant/HelperStyles.h"
#include "assistant/MusicMap.h"
#include "assistant/Lesson.h"
#include "assistant/Prompt.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <iostream>
#include <set>

using namespace bb;

namespace
{
juce::var parse (const char* json) { return juce::JSON::parse (juce::String (json)); }
// the hits in the open pattern of the channels whose sound is of a category
int hitsOf (const juce::var& S, const juce::String& category)
{
    int hits = 0;
    const auto p = model::curPat (S);
    for (auto& c : *js::get (S, "channels").getArray())
        if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && s->cat == category)
            if (const auto* st = js::get (js::get (js::get (p, "data"), js::get (c, "id").toString()), "steps").getArray())
                for (auto& v : *st)
                    hits += js::toNumber (v) > 0 ? 1 : 0;
    return hits;
}
juce::String typeIn (const juce::var& S, const juce::StringArray& categories) // the last channel of one of them
{
    juce::String t;
    for (auto& c : *js::get (S, "channels").getArray())
        if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && categories.contains (s->cat))
            t = s->id;
    return t;
}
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

TEST_CASE ("Assistant: notes split up, and another sound with the same chords", "[assistant]")
{
    const auto song = model::demo();
    const auto after = [&song] (const char* ask, int channels)
    {
        INFO (ask);
        juce::Random rnd (4);
        const auto reply = assistant::local (ask, song, rnd);
        model::ProjectState st;
        st.setProject (js::deepCopy (song));
        assistant::Hooks none;
        const auto was = js::get (song, "channels").size();
        CHECK (assistant::run (st, reply.actions, none).errors.isEmpty());
        CHECK (js::get (st.project(), "channels").size() == was + channels);
        return st.project();
    };
    const auto notesOf = [] (const juce::var& S, const juce::String& id)
    {
        juce::Array<juce::var> all;
        for (auto& p : *js::get (S, "patterns").getArray())
            if (const auto* ns = js::get (js::get (js::get (p, "data"), id.toRawUTF8()), "notes").getArray())
                all.addArray (*ns);
        return all;
    };
    juce::String lead;
    for (auto& c : *js::get (song, "channels").getArray())
        if (js::get (c, "name").toString() == "Lead")
            lead = js::get (c, "id").toString();
    REQUIRE (lead.isNotEmpty());
    const auto split = notesOf (after ("Split lead up into 4", 0), lead), whole = notesOf (song, lead);
    CHECK (split.size() == whole.size() * 4);
    // the new sound plays short notes, each of them one the chords have at that moment
    const auto S = after ("Make a rythmic synth playing the same chords as the chord progression", 1);
    const auto added = notesOf (S, js::get (S, "sel").toString());
    REQUIRE (added.size() > 6);
    for (auto& n : added)
        CHECK (js::toNumber (js::get (n, "l")) <= 1.5);
}

TEST_CASE ("Assistant: what the helper answers before the offline AI is asked", "[assistant]")
{
    const auto song = model::demo();
    for (auto* q : { "Can you please make me a Nettspend type beat for tonight", "i want you to make a beat that sounds like Pharrell Williams",
                     "Make a rythmic synth playing the same chords as the chord progression", "could you please split every note of the lead into 4 pieces" })
    {
        INFO (q);
        CHECK (assistant::helperKnows (q, song));
    }
    for (auto* q : { "honestly the bass is drowning out the tune whenever they play together", "what makes a lofi beat feel so relaxed compared to other styles?",
                     "Make me a drill beat, then turn the hats down and add some reverb to the lead" })
    {
        INFO (q);
        CHECK_FALSE (assistant::helperKnows (q, song));
    }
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
    CHECK (hitsOf (st.project(), "Kicks") > 0);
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
    // the notes in the open pattern, by what plays them: "chords", "bass", "lead"
    int part (const juce::String& role)
    {
        int n = 0;
        for (auto& c : *js::get (st.project(), "channels").getArray())
            if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && assistant::roleOf (s->cat) == role)
                n += js::get (js::get (js::get (model::curPat (st.project()), "data"), js::get (c, "id").toString()), "notes").size();
        return n;
    }
    int notes (const juce::String& type)
    {
        for (auto& c : *js::get (st.project(), "channels").getArray())
            if (js::get (c, "type").toString() == type)
                return js::get (js::get (js::get (model::curPat (st.project()), "data"), js::get (c, "id").toString()), "notes").size();
        return 0;
    }
};
// the next message of a conversation
void also (Told& told, const juce::String& text, int seed = 5)
{
    auto* t = &told;
    juce::Random rnd (seed);
    const auto r = assistant::local (text, t->st.project(), rnd);
    t->say = r.say;
    t->kinds.clear();
    for (auto& a : r.actions)
        t->kinds.addIfNotAlreadyThere (js::get (a, "do").toString());
    assistant::Hooks hooks;
    hooks.setMetronome = [] (bool) {};
    hooks.undo = [t] (bool redo) { if (redo) t->st.redo(); else t->st.undo(); };
    const auto x = assistant::run (t->st, r.actions, hooks);
    t->done = x.done;
    t->errors = x.errors;
    t->guide = x.guide;
}
std::unique_ptr<Told> tell (const juce::String& text, int seed = 3)
{
    assistant::forgetTalk();
    auto t = std::make_unique<Told>();
    t->st.setProject (model::demo());
    also (*t, text, seed);
    return t;
}
} // namespace

namespace
{
juce::String idNamed (Told& t, const char* name)
{
    for (auto& c : *js::get (t.st.project(), "channels").getArray())
        if (js::get (c, "name").toString() == name)
            return js::get (c, "id").toString();
    return {};
}
juce::Array<juce::var> notesOf (Told& t, const char* pattern, const char* channel)
{
    const auto id = idNamed (t, channel);
    for (auto& p : *js::get (t.st.project(), "patterns").getArray())
        if (js::get (p, "name").toString() == pattern)
            if (const auto* a = js::get (js::get (js::get (p, "data"), id), "notes").getArray())
                return *a;
    return {};
}
juce::String json (const juce::Array<juce::var>& a) // (76 and 76.0 are the same note)
{
    juce::String s;
    for (auto& n : a)
        for (auto* k : { "p", "s", "l" })
            s << k << juce::String (js::toNumber (js::get (n, k)), 2) << " ";
    return s;
}
} // namespace

TEST_CASE ("The built-in helper changes a part that is there", "[assistant][helper]")
{
    const auto fresh = tell ("hello");
    const auto was = notesOf (*fresh, "Melody", "Lead");
    REQUIRE (was.size() == 7);
    // the ones that weren't understood
    for (auto* text : { "Change the lead up", "Change lead end", "Change lead", "change the melody", "ok good, now change the lead", "I don't like the lead, change it", "the lead is boring", "rewrite the melody", "reverse the melody", "make the melody simpler", "make the lead higher", "bro the lead sucks fr" })
      for (int seed : { 1, 2, 3, 4 })
      {
        INFO (text << ", seed " << seed);
        const auto t = tell (text, seed);
        CHECK (t->errors.isEmpty());
        CHECK_FALSE (t->say.contains ("didn't"));
        const auto now = notesOf (*t, "Melody", "Lead");
        CHECK_FALSE (now.isEmpty());
        CHECK (json (now) != json (was));
        CHECK (js::get (t->st.project(), "patterns").size() == js::get (fresh->st.project(), "patterns").size()); // in place
        CHECK (js::get (t->st.project(), "channels").size() == 7);
      }
    // the ending: what comes before it stays
    {
        const auto now = notesOf (*tell ("change the ending of the lead"), "Melody", "Lead");
        for (int i = 0; i < was.size(); ++i)
            if (js::toNumber (js::get (was[i], "s")) < 12)
                CHECK (js::toNumber (js::get (now[i], "p")) == js::toNumber (js::get (was[i], "p")));
    }
    CHECK (notesOf (*tell ("delete the last note of the lead"), "Melody", "Lead").size() == 6);
    CHECK (notesOf (*tell ("harmonize the lead"), "Melody", "Lead").size() == 14);
    CHECK (notesOf (*tell ("add 7ths to the chords"), "Chords", "Pad").size() == 16);
    CHECK (tell ("what chords are these")->say.contains ("Am"));
    {
        auto t = tell ("change the last chord to Dm");
        also (*t, "what chords are these");
        CHECK (t->say.contains ("Dm**"));
    }
    CHECK (json (notesOf (*tell ("copy the lead to the pad"), "Melody", "Pad")) == json (was));
    // a part of it that isn't there is no reason to delete the channel
    for (auto* text : { "delete the second bar of the lead", "delete the weird bit in the lead" })
        CHECK (js::truthy (tell (text)->ch ("Lead")));
    CHECK_FALSE (js::truthy (tell ("remove the lead")->ch ("Lead")));
}

TEST_CASE ("The built-in helper remembers what the talk is about", "[assistant][helper]")
{
    const auto rev = [] (Told& t, const char* name) { return js::toNumber (js::get (t.ch (name), "rev")); };
    auto t = tell ("more reverb on the lead");
    const double one = rev (*t, "Lead");
    also (*t, "a bit more");
    const double two = rev (*t, "Lead");
    CHECK (two > one);
    also (*t, "too much");
    CHECK (rev (*t, "Lead") < two);
    const double pad = rev (*t, "Pad");
    also (*t, "same for the pad");
    CHECK (rev (*t, "Pad") > pad);
    also (*t, "undo");
    CHECK (rev (*t, "Pad") == pad);

    t = tell ("change the lead");
    const auto first = json (notesOf (*t, "Melody", "Lead"));
    also (*t, "again");
    const auto second = json (notesOf (*t, "Melody", "Lead"));
    CHECK (second != first);
    also (*t, "make it an octave higher and give it some delay");
    CHECK (js::toNumber (js::get (t->ch ("Lead"), "dly")) > 0);

    t = tell ("what should i add next");
    also (*t, "yes, do it"); // what it suggested
    CHECK_FALSE (t->done.isEmpty());

    // nothing said yet: it asks, rather than guess
    for (auto* text : { "a bit more", "same for the bass", "add that", "too much" })
    {
        INFO (text);
        CHECK (tell (text)->done.isEmpty());
    }
    // "another one" doesn't come back to one that was heard
    t = tell ("change the kick");
    juce::StringArray heard { "kick" };
    for (int i = 0; i < 5; ++i)
    {
        const auto type = js::get (js::get (t->st.project(), "channels")[0], "type").toString();
        CHECK_FALSE (heard.contains (type));
        heard.add (type);
        also (*t, "nah, another one", 7 + i);
    }
}

TEST_CASE ("The built-in helper works on the song as a whole", "[assistant][helper]")
{
    const auto bars = [] (Told& t) { return model::songLen (t.st.project()) / 16; };
    const double was = bars (*tell ("hello"));
    CHECK (bars (*tell ("arrange it into a song")) == was + 36);
    CHECK (bars (*tell ("add an intro")) == was + 4);
    CHECK (bars (*tell ("make an 8 bar intro with just the chords")) == was + 8);
    CHECK (bars (*tell ("add a verse and a chorus")) == was + 16);
    CHECK (bars (*tell ("make the song longer")) >= was * 2);
    CHECK (js::get (model::curPat (tell ("make a new pattern called Verse")->st.project()), "name").toString() == "Verse");
    // the mood: minor, slower; the style: other drums, the same melody
    const auto fresh = tell ("hello");
    auto t = tell ("make it more trap");
    CHECK (json (notesOf (*t, "Melody", "Lead")) == json (notesOf (*fresh, "Melody", "Lead")));
    CHECK (js::toNumber (js::get (t->st.project(), "bpm")) == 140);
    CHECK (js::toNumber (js::get (tell ("make the song sadder")->st.project(), "bpm")) < 122);
    // what is left out stays out, and each part gets its instrument
    CHECK (idNamed (*tell ("make a drill beat without a snare"), "Snare").isEmpty());
    t = tell ("make a dark trap beat in C minor with a flute melody and an 808 at 145");
    CHECK (js::toNumber (js::get (t->st.project(), "bpm")) == 145);
    CHECK (idNamed (*t, "Flute").isNotEmpty());
    CHECK (js::toNumber (js::get (t->st.project(), "key")) == 0);
}

TEST_CASE ("The built-in helper's sounds fit the style, and aren't always the same ones", "[assistant][helper]")
{
    // every sound and rhythm in the tables is a real one
    const auto& cat = model::SoundCatalog::builtIn();
    const auto good = [&cat] (const assistant::Style& s)
    {
        INFO (s.id.toStdString());
        CHECK_FALSE (s.grooves.empty());
        CHECK (s.why.isNotEmpty());
        CHECK_FALSE (s.chords.empty());
        for (auto& [role, ids] : s.sounds)
            for (auto& id : ids)
            {
                INFO (role.toStdString() << " " << id.toStdString());
                CHECK (cat.find (id) != nullptr);
            }
        for (auto* role : { "bass", "chords", "lead" })
            CHECK (s.soundsFor (role).size() >= 1);
        for (auto& g : s.grooves)
            for (auto& [role, steps] : g)
            {
                INFO (role.toStdString() << " " << steps.toStdString());
                CHECK ((steps.length() == 16 || steps.length() == 32)); // (one bar or two)
                CHECK (steps.containsOnly ("xo-0123456789")); // (o: a soft one)
                CHECK (s.soundsFor (role).size() >= 1);
            }
    };
    for (auto& s : assistant::genreStyles())
        good (s);
    for (auto& s : assistant::artistStyles())
    {
        good (s);
        CHECK (assistant::genreStyle (s.genre) != nullptr);
        CHECK ((s.lo >= 40 && s.hi >= s.lo && s.hi <= 240));
        // found by its name, and played at its speed
        const auto t = tell ("make a beat like " + s.name);
        INFO (s.name.toStdString() << ": " << t->say.toStdString());
        CHECK (t->errors.isEmpty());
        const auto known = assistant::musicCalled (s.name, true); // ("Pharrell" is Pharrell Williams)
        CHECK (t->say.containsIgnoreCase ("**" + (known ? known->name : s.name) + "**"));
        const auto bpm = js::toNumber (js::get (t->st.project(), "bpm"));
        CHECK ((bpm >= s.lo && bpm <= s.hi));
        CHECK (t->kinds.contains ("notes"));
        CHECK (t->kinds.contains ("steps"));
    }
    // asked for over and over: other sounds, rhythms and chords, and the rack doesn't grow for ever
    std::set<juce::String> kicks, leads, basses, rhythms;
    auto t = tell ("make a trap beat with bass, chords and a melody", 1);
    for (int seed = 2; seed < 40; ++seed)
    {
        kicks.insert (typeIn (t->st.project(), { "Kicks" }));
        basses.insert (typeIn (t->st.project(), { "808s", "Bass" }));
        leads.insert (typeIn (t->st.project(), { "Leads", "Plucks", "Mallets & Bells", "Strings & Brass", "Keys", "Vox" }));
        if (seed < 20)
            t = tell ("make a trap beat with bass, chords and a melody", seed);
        else
            also (*t, "again", seed);
    }
    CHECK (kicks.size() >= 4);
    CHECK (basses.size() >= 4);
    CHECK (leads.size() >= 5);
    CHECK (js::get (t->st.project(), "channels").size() <= 34);
    CHECK (js::get (t->st.project(), "patterns").size() > 15); // ("again" made a new one each time)
    // of two kicks, "the kick" is the one that plays in the open pattern
    t = tell ("make a trap beat");
    also (*t, "the kick is too loud");
    CHECK (t->value ("Kick", "vol") == .8);
    CHECK (js::toNumber (js::get (model::findCh (t->st.project(), typeIn (t->st.project(), { "Kicks" })), "vol")) < .79);
    std::set<juce::String> added;
    for (int seed = 1; seed < 12; ++seed)
        added.insert (typeIn (tell ("add a kick", seed * 7654321)->st.project(), { "Kicks" }));
    CHECK (added.size() >= 5);
    // in a new project, the channels nothing plays on get the sounds, instead of a second set
    {
        assistant::forgetTalk();
        Told n;
        n.st.setProject (model::blank (16, 120));
        also (n, "make a house beat");
        CHECK (hitsOf (n.st.project(), "Kicks") >= 4);
        int count = 0;
        for (auto& c : *js::get (n.st.project(), "channels").getArray())
            if (const auto* s = cat.find (js::get (c, "type").toString()); s != nullptr && s->cat == "Kicks")
                ++count;
        CHECK (count == 1);
    }
}

TEST_CASE ("The built-in helper knows how well-known artists and songs sound", "[assistant][helper]")
{
    const auto bpm = [] (Told& t) { return js::toNumber (js::get (t.st.project(), "bpm")); };
    auto t = tell ("make something that feels like Blinding Lights");
    CHECK (bpm (*t) == 171);
    CHECK (js::toNumber (js::get (t->st.project(), "key")) == 5);
    t = tell ("make it sound like metro boomin");
    CHECK (t->kinds.contains ("sound"));
    CHECK_FALSE (t->kinds.contains ("notes")); // (the melody stays)
    CHECK ((bpm (*t) >= 130 && bpm (*t) <= 150));
    t = tell ("change the lead to something like billie eilish");
    CHECK (t->kinds.contains ("sound"));
    CHECK_FALSE (t->kinds.contains ("steps"));
    CHECK (typeIn (t->st.project(), { "Bass" }) == "bass");
    for (auto* q : { "how does metro boomin make his beats", "what makes drake's music sound like that", "what bpm is blinding lights", "i love kanye" })
    {
        INFO (q);
        t = tell (q);
        CHECK (t->done.isEmpty());
        CHECK (t->say.contains ("BPM"));
    }
    // ordinary words that are names too
    for (auto* q : { "make it closer", "bring the water sound closer", "in the future I want more reverb", "turn the lead down by half", "make the bass fade in", "yellow" })
    {
        INFO (q);
        CHECK_FALSE (assistant::exampleIn (q).has_value());
    }
    CHECK (assistant::exampleIn ("a type beat in the style of Future").has_value());
    CHECK (assistant::exampleIn ("make a beat like the song \"Closer\"").has_value());
}

TEST_CASE ("The built-in helper does what was said, not something near it", "[assistant][helper]")
{
    const auto fresh = tell ("hello");
    const auto low = [] (Told& t, const char* name) { const auto e = js::get (t.ch (name), "eq"); return e.size() > 0 ? js::toNumber (e[0]) : 0.0; };
    {
        // (the app listens to each channel for this one: mix/Finish)
        juce::Random r2 (1);
        const auto r = assistant::local ("clean the low end", fresh->st.project(), r2);
        REQUIRE (r.actions.size() == 1);
        CHECK (js::get (r.actions[0], "do").toString() == "finish");
        CHECK (js::truthy (js::get (r.actions[0], "balance")));
    }
    CHECK (low (*tell ("clean the low end"), "Kick") <= low (*fresh, "Kick"));
    CHECK (js::toNumber (js::get (tell ("turn the hats down to 30")->ch ("Closed hat"), "vol")) == .3);
    {
        const auto t = tell ("what if the lead was a violin");
        CHECK (t->done.joinIntoString (" ").containsIgnoreCase ("violin"));
        CHECK (t->kinds.contains ("sound"));
    }
    {
        const auto t = tell ("write a simple beat with just kick and hats");
        CHECK (hitsOf (t->st.project(), "Kicks") > 0);
        CHECK (hitsOf (t->st.project(), "Claps") + hitsOf (t->st.project(), "Snares") == 0);
    }
    {
        // the named pattern, not the one that is open
        const auto t = tell ("put the chords pattern in the song at bar 4");
        CHECK (t->done.joinIntoString (" ").contains ("Chords"));
        CHECK (js::get (t->st.project(), "patterns").size() == js::get (fresh->st.project(), "patterns").size());
    }
    CHECK (js::get (tell ("delete the chords pattern")->st.project(), "patterns").size() == js::get (fresh->st.project(), "patterns").size() - 1);
    CHECK_FALSE (tell ("clear this pattern")->steps ("Clap").contains ("x"));
    CHECK (js::toNumber (js::get (tell ("slow it down to 85")->st.project(), "bpm")) == 85);
    {
        const auto t = tell ("add an open hat on the and of 4");
        CHECK (t->steps ("Open hat")[14] == 'x');
        CHECK (js::get (t->st.project(), "channels").size() == js::get (fresh->st.project(), "channels").size());
    }
    CHECK (js::toNumber (js::get (tell ("make the clap pop more")->st.project(), "bpm")) == 122); // (not pop music)
    // "no open hats": quiet, not gone
    CHECK (js::truthy (tell ("no open hats")->ch ("Open hat")));
}

TEST_CASE ("The built-in helper understands how people write", "[assistant][helper]")
{
    // text, an action it takes ("" for an answer in words); no line is met with "I didn't understand"
    static const std::vector<std::pair<const char*, const char*>> lines {
        { "OK good, now add a lead", "notes" },
        { "switch up the lead", "notes" },
        { "spice up the melody", "notes" },
        { "give me a different melody", "notes" },
        { "start the lead over", "notes" },
        { "make the end of the lead different", "notes" },
        { "the ending of the melody sounds weird", "notes" },
        { "make the first half of the melody different", "notes" },
        { "make the melody go down at the end", "notes" },
        { "fewer notes in the lead", "notes" },
        { "more notes in the bass", "notes" },
        { "the melody is too fast", "notes" },
        { "make the lead notes longer", "notes" },
        { "make the lead staccato", "notes" },
        { "shift the bass up 2 steps", "notes" },
        { "the lead is too high", "notes" },
        { "arpeggiate the chords", "notes" },
        { "make the chords play on every beat", "notes" },
        { "make the bass follow the kick", "notes" },
        { "can u make the bass hit with the kick", "notes" },
        { "add a harmony to the melody", "notes" },
        { "quantize the lead", "notes" },
        { "make the bassline more funky", "notes" },
        { "double the hats", "steps" },
        { "take out some kicks", "steps" },
        { "simplify the drums", "steps" },
        { "change the drums", "steps" },
        { "add a drum fill", "steps" },
        { "add a hat roll at the end", "steps" },
        { "shift the clap one step to the right", "steps" },
        { "move the kick to the first beat", "steps" },
        { "remove the kick on beat 3", "steps" },
        { "add a kick on step 11", "steps" },
        { "put a hat on every step", "steps" },
        { "make the hats play every 8th note", "steps" },
        { "swap the clap and the kick", "steps" },
        { "add trap hats", "steps" },
        { "make the drums sound like house", "steps" },
        { "humanize the drums", "steps" },
        { "add some percussion", "steps" },
        { "add ghost notes to the snare", "steps" },
        { "it's boring", "steps" },
        { "switch it up", "steps" },
        { "it sounds too robotic", "steps" },
        { "bro the hats are trash change them", "sound" },
        { "change the lead's sound", "sound" },
        { "pick a better kick", "sound" },
        { "I need a harder kick", "sound" },
        { "change the lead to something softer", "sound" },
        { "make the hats sound more real", "sound" },
        { "put the melody on a guitar", "sound" },
        { "play the chords on a rhodes", "sound" },
        { "turn the lead into a trumpet", "sound" },
        { "make the melody sound like a music box", "sound" },
        { "the bass is drowning everything out", "mix" },
        { "i can't hear the melody", "mix" },
        { "the hats are way too loud bro turn them down", "mix" },
        { "i want the drums to hit harder and the melody to be softer", "mix" },
        { "solo the drums and bass", "mix" },
        { "mute everything but the drums", "mix" },
        { "make the bass louder than the kick", "mix" },
        { "turn the bass down by 20%", "mix" },
        { "kill the reverb on the lead", "mix" },
        { "i want more bass", "mix" },
        { "make the lead wider and give it more reverb", "mix" },
        { "pan the hats left and the clap right", "mix" },
        { "make it dreamy", "mix" },
        { "make it more chill", "mix" },
        { "mix it for me", "finish" },
        { "bring back the hats", "mix" },
        { "make the clap sound bigger", "mix" },
        { "clear the lead", "clear" },
        { "remove the drums", "clear" },
        { "keep only the kick and the bass", "clear" },
        { "delete the bass notes", "clear" },
        { "give me a version without the drums", "copyPattern" },
        { "the kick and bass are fighting", "sidechain" },
        { "fade in the pad", "automate" },
        { "put the drums in the playlist from bar 5 to 13", "place" },
        { "add a drop", "place" },
        { "make a build up", "place" },
        { "end the song with the chords", "place" },
        { "put it all together", "place" },
        { "make it 3 minutes long", "repeatSong" },
        { "put everything in A minor", "scale" },
        { "150", "tempo" },
        { "halve the tempo", "tempo" },
        { "make it slower and darker", "tempo" },
        { "write a bass line that follows the kick", "notes" },
        { "add drums, bass, chords and a melody in F minor at 140 bpm", "notes" },
        { "make a chill lofi beat with a rhodes and a soft bass, no snare, at 78 bpm", "steps" },
        { "make the kick louder, the hats quieter and add a flute", "addChannel" },
        { "I liked it better before", "undo" },
        { "not like that", "undo" },
        { "undo the last 3 changes", "undo" },
        { "what notes is the lead playing", "" },
        { "which sound is the lead", "" },
        { "what's in this pattern", "" },
        { "where is my kick", "" },
        { "how do i make a drop", "" },
        { "give me some ideas", "" },
        { "change the vibe", "" },
        { "good", "" },
        { "tell me a joke", "" },
        { "do you like it", "" },
        { "add something cool", "" },
        { "tighten up the drums", "steps" },
        { "clear this pattern", "clear" },
        { "what if the lead was a violin", "sound" },
        { "let's hear it with a piano", "sound" },
        { "can we try the bass on a saw wave", "sound" },
        { "the clap sounds cheap", "sound" },
        { "the lead is piercing", "mix" },
        { "the kick is too long", "mix" },
        { "turn the hats down to 30", "mix" },
        { "clean the low end", "finish" },
        { "everything sounds messy", "finish" },
        { "make this sound expensive", "finish" },
        { "kick up snare down", "mix" },
        { "no open hats", "mix" },
        { "put the chords pattern in the song at bar 4", "place" },
        { "make a second drop", "place" },
        { "loop the first 8 bars", "loop" },
        { "i like the lead but the rhythm is off", "notes" },
        { "the old one was better", "undo" },
        { "make it in D", "scale" },
        { "put it in F sharp minor", "scale" },
        { "drop the tempo by 10", "tempo" },
        { "i want the hi hats to go crazy", "steps" },
        { "make the hats quieter on the off beats", "steps" },
        { "less hats more kick", "steps" },
        { "can you explain what an arpeggio is", "" },
        { "how do i delete a channel", "" },
        { "how do i connect claude", "" },
        { "does this sound good", "" },
        { "which channel is the loudest", "" },
        { "how many bars is the pattern", "" },
        { "slow it down to 85", "tempo" },
        { "add an open hat on the and of 4", "steps" },
        { "the drums feel empty", "steps" },
        { "i need something for the background", "" },
        { "make the hats 16th notes", "steps" },
        { "make the kick and the bass hit together", "notes" },
        { "make my song end properly", "place" },
        { "make the second half louder", "" },
        { "change the clap to something like a finger snap", "sound" },
        { "make the lead hit on the offbeats", "notes" },
        { "make everything a bit softer except the kick", "mix" },
        { "put a tambourine on 2 and 4", "steps" },
    };
    for (auto& [text, kind] : lines)
    {
        INFO (text);
        const auto t = tell (text);
        CHECK (t->errors.isEmpty());
        CHECK_FALSE (t->say.contains ("I didn't understand"));
        CHECK_FALSE (t->say.contains ("I didn't get this part"));
        if (juce::String (kind).isEmpty())
            CHECK (t->done.isEmpty());
        else
            CHECK (t->kinds.contains (kind));
        // nothing goes unless it's asked for
        if (! juce::String (text).containsIgnoreCase ("remove") && ! juce::String (text).containsIgnoreCase ("get rid"))
        {
            CHECK_FALSE (t->kinds.contains ("deleteChannel"));
            CHECK_FALSE (t->kinds.contains ("deletePattern"));
        }
    }
}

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
    CHECK (tell ("make an arp in A minor")->part ("lead") == 32);
    {
        auto t = tell ("make a house beat with chords and a bass line");
        CHECK (t->part ("chords") + t->part ("lead") > 5);
        CHECK (t->part ("bass") > 4);
        CHECK_FALSE (t->say.contains ("a melody"));
        CHECK (hitsOf (t->st.project(), "Kicks") > 0);
        CHECK (js::toNumber (t->st.project(), "bpm") == 124);
    }
    {
        auto t = tell ("make me something");
        CHECK (t->part ("lead") + t->part ("chords") > 4);
        CHECK (t->part ("bass") > 2);
        CHECK (js::toNumber (js::get (model::curPat (t->st.project()), "len")) == 32);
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
        auto t = tell ("make a drill beat");
        also (*t, "another one");
        CHECK (t->say.contains ("drill"));
    }
    CHECK (tell ("make a beat inspired by Zorblax Quintet")->say.contains ("don't know"));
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

TEST_CASE ("Helper: several sounds at once, and a pattern for them", "[assistant]")
{
    const auto count = [] (const juce::var& S, const char* cat)
    {
        int n = 0;
        for (auto& c : *js::get (S, "channels").getArray())
            if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && s->cat == cat)
                ++n;
        return n;
    };
    const auto hits = [] (const juce::var& S, const juce::var& c)
    {
        const auto cell = js::get (js::get (model::curPat (S), "data"), js::get (c, "id").toString());
        juce::String s;
        if (const auto* st = js::get (cell, "steps").getArray())
            for (auto& x : *st)
                s << (js::toNumber (x) > 0 ? "x" : "-");
        return s;
    };
    {
        const auto t = tell ("Add 5 different snares and make a pattern for them");
        const auto& S = t->st.project();
        CHECK (t->errors.isEmpty());
        CHECK (count (S, "Snares") == 5);
        // each is another sound and has its own hits, in a new pattern
        std::set<juce::String> sounds, parts;
        for (auto& c : *js::get (S, "channels").getArray())
            if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s->cat == "Snares")
            {
                sounds.insert (s->id);
                parts.insert (hits (S, c));
                CHECK (hits (S, c).containsChar ('x'));
            }
        CHECK (sounds.size() == 5);
        CHECK (parts.size() == 5);
    }
    CHECK (count (tell ("add three kicks")->st.project(), "Kicks") == 4); // (and the one that was there)
    CHECK (count (tell ("make a pattern using 3 different claps")->st.project(), "Claps") == 4);
    {
        const auto t = tell ("add a violin, a trumpet and two pads");
        CHECK (count (t->st.project(), "Strings & Brass") == 2);
        CHECK (count (t->st.project(), "Pads") == 3);
        also (*t, "make them quieter");
        CHECK (t->done.joinIntoString (" ").contains ("Violin"));
        CHECK_FALSE (t->done.joinIntoString (" ").contains ("Kick"));
    }
    // "them" is what was added, never the kick that was there
    for (auto* q : { "add 3 kicks then delete them", "add 3 kicks and a snare then delete them" })
    {
        const auto t = tell (q);
        CHECK (t->ch ("Kick").isObject());
        CHECK (count (t->st.project(), "Kicks") == 1);
    }
    // "808" is a sound, not a number of them
    CHECK (count (tell ("make the 808 slide more")->st.project(), "808s") == count (model::demo(), "808s"));
}

TEST_CASE ("Music map: every style makes a whole beat of its own, at its speed", "[assistant]")
{
    std::set<juce::String> drums;
    for (auto& s : assistant::mapStyles())
    {
        INFO (s.id);
        for (auto& [role, ids] : s.sounds)
            for (auto& id : ids)
                CHECK (model::SoundCatalog::builtIn().find (id) != nullptr);
        const auto named = assistant::musicCalled (s.name, false);
        REQUIRE (named.has_value());
        if (named->artist || assistant::genreStyle (s.name.toLowerCase()) != nullptr)
            continue; // (a main genre keeps its own beats)
        const auto t = tell ("make a " + s.name + " type beat");
        INFO (t->say);
        const auto bpm = js::toNumber (t->st.project(), "bpm");
        CHECK ((bpm >= named->style.lo && bpm <= named->style.hi));
        CHECK (t->kinds.contains ("notes"));
        juce::String all;
        for (auto& g : s.grooves)
            for (auto& [role, st] : g)
                if (! juce::StringArray { "bass", "chords", "lead" }.contains (role))
                    all << role << st;
        CHECK ((all.isEmpty() || drums.insert (all).second));
    }
}

TEST_CASE ("Music map: names are found where they are meant, and only there", "[assistant]")
{
    const auto count = assistant::musicCount();
    CHECK (count.styles > 100);
    CHECK (count.genres > 1000);
    CHECK (count.artists > 2000);
    const auto name = [] (const char* q) { const auto m = assistant::musicNamed (juce::String::fromUTF8 (q)); return m ? m->name : juce::String(); };
    CHECK (name ("make a nettspend type beat") == "Nettspend");
    CHECK (name ("Nettspend type beat") == "Nettspend");
    CHECK (name ("make a netspend type beat") == "Nettspend");
    CHECK (name ("What makes Kaytranada's drums bounce?") == "Kaytranada");
    CHECK (name ("what makes kaytranadas drums bounce") == "Kaytranada");
    CHECK (name ("make me a pharrell williams type beat").startsWith ("Pharrell"));
    CHECK (name ("a beat in the style of osamason please") == "OsamaSon");
    CHECK (name ("make a sample drill beat").equalsIgnoreCase ("sample drill"));
    CHECK (name ("i want something like beyonce") == juce::String::fromUTF8 ("Beyonc\xc3\xa9"));
    // everyday requests name nobody
    for (auto* q : { "make the bass louder", "add some reverb to the lead", "make the future chords softer", "bounce the song", "add a snap on 2 and 4", "make it darker", "add 5 different snares and make a pattern for them",
                     "turn the drums down", "change the clap to something like a finger snap", "make the hats swing", "make the whole thing sound like a dream", "make a beat", "give me a sad melody", "what is reverb", "make the lead brighter and wider" })
    {
        INFO (q);
        CHECK (name (q).isEmpty());
    }
}

TEST_CASE ("Helper: an artist it doesn't know is asked about, never guessed", "[assistant]")
{
    const auto t = tell ("make a zxcvbo type beat");
    CHECK (t->kinds.isEmpty());
    CHECK (t->say.contains ("don't know **zxcvbo**"));
    const auto then = tell ("it's like rage");
    CHECK (then->kinds.contains ("steps"));
    CHECK (then->say.contains ("Got it"));
    // a description isn't a name
    for (auto* q : { "make a hard type beat", "make a sad piano type beat", "make a type beat" })
    {
        INFO (q);
        CHECK (tell (q)->kinds.contains ("steps"));
    }
    // questions about music aren't questions about the buttons
    for (auto* q : { "What makes Kaytranada's drums bounce?", "what makes a house beat loop so well", "how do i make my drums bounce" })
    {
        INFO (q);
        CHECK_FALSE (tell (q)->kinds.contains ("guide"));
    }
    CHECK (tell ("how do i bounce the song to mp3")->kinds.contains ("guide"));
}

TEST_CASE ("Helper: long messages, one request after the other", "[assistant]")
{
    const auto did = [] (const juce::String& message, const juce::StringArray& wanted)
    {
        const auto t = tell (message);
        const auto all = t->done.joinIntoString (" | ");
        INFO (message << "\n" << all << "\n" << t->say);
        CHECK (t->errors.isEmpty());
        for (auto& w : wanted)
        {
            INFO (w);
            CHECK (all.contains (w));
        }
        return all;
    };
    const auto intro = did ("slow it down to 90, take the hats out of the intro, make the bass louder and add some reverb to the lead", { "Tempo 90", "left out of the song", "Mix for Bass", "Mix for Lead" });
    CHECK_FALSE (intro.contains ("Deleted"));
    did ("change the lead to a piano, move it up an octave, add some reverb and make it a little quieter", { "Lead now plays Concert Grand", "Mix for Concert Grand" });
    did ("first mute the pad, then make the bass follow the kick, and after that write a new melody", { "Mix for Pad", "notes for Bass", "notes for Lead" });
    did ("i think the hats are too busy and the clap is way too loud, also the whole thing feels a little slow so speed it up a bit", { "Closed hat steps", "Mix for Clap", "Tempo" });
    // what is to stay as it is stays
    const auto drums = did ("make the drums louder but keep the kick where it is, then add an intro and an outro", { "Mix for Clap", "Mix for Closed hat", "Moved the song" });
    CHECK_FALSE (drums.contains ("Mix for Kick"));
    // "off" isn't more of it
    const auto t = tell ("take the reverb off the lead");
    for (auto& c : *js::get (t->st.project(), "channels").getArray())
        if (js::get (c, "name").toString() == "Lead")
            CHECK (js::toNumber (js::get (c, "rev")) == 0);
    // an effect isn't a sound ("Reverb Clap" is one)
    CHECK (tell ("put some reverb on the lead")->ch ("Lead").isObject());
    CHECK (tell ("put some reverb on the lead")->value ("Lead", "rev") > model::findCh (model::demo(), "Lead")["rev"].operator double());
    // what isn't understood is said, not left out in silence
    CHECK (tell ("mute the clap, turn the bass up and make the flurb more zonky")->say.contains ("flurb"));
}

// prints what the helper does with each line of the file in BB_HELPER_LINES (not part of the normal run)
TEST_CASE ("Music map: every name on the list is found in a request", "[.musicnames]")
{
    // (BB_MUSIC_LIST=data/music.txt)
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_MUSIC_LIST", {})).readLines (lines);
    int n = 0, wrong = 0;
    double longest = 0;
    juce::String slow;
    for (auto& l : lines)
    {
        const auto f = juce::StringArray::fromTokens (l, "\t", "");
        if (f[0] != "A")
            continue;
        ++n;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto m = assistant::musicNamed ("make a " + f[1] + " type beat");
        if (const auto ms = juce::Time::getMillisecondCounterHiRes() - t0; ms > longest)
        {
            longest = ms;
            slow = f[1];
        }
        if (! m || ! m->name.equalsIgnoreCase (f[1]))
            if (++wrong <= 110)
                std::cout << f[0] << " " << f[1] << " -> " << (m ? m->name : juce::String ("nothing")) << "\n";
    }
    std::cout << n << " names, " << wrong << " taken for something else; slowest " << longest << " ms (" << slow << ")\n";
}

TEST_CASE ("Helper: what a request is read as", "[.helperread]")
{
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_HELPER_LINES", {})).readLines (lines);
    for (auto& l : lines)
        if (l.isNotEmpty())
        {
            const auto c = assistant::cleaned (l);
            const auto n = assistant::musicNamed (c);
            const auto ex = assistant::exampleIn (c);
            std::cout << "> " << l << "\n   cleaned: " << c << "\n   named: " << (n ? n->name + (n->artist ? " (artist)" : "") + (n->guessed ? " (guessed)" : "") : juce::String ("-"))
                      << "\n   like: " << (ex ? ex->style.name + " | rest: " + ex->rest : juce::String ("-")) << "\n";
        }
}

TEST_CASE ("Helper: a pattern or a melody for one channel", "[assistant]")
{
    const auto wrote = [] (const Told& t, const juce::String& words)
    {
        INFO (t.say << " [" << t.done.joinIntoString (" | ") << "]");
        CHECK (t.done.joinIntoString (" | ").contains (words));
    };
    // (a channel made just before, in the user's words of 24 December)
    auto t = tell ("add vox");
    also (*t, "vox pattern");
    wrote (*t, "notes for Vox Ah");
    CHECK_FALSE (t->say.contains ("vocal studio"));
    also (*t, "write a melody on vox ah"); // (what the helper itself suggests)
    wrote (*t, "notes for Vox Ah");
    also (*t, "make a pattern for it");
    wrote (*t, "notes for Vox Ah");
    // none in the song yet: added first
    wrote (*tell ("vox pattern"), "notes for Vox Ah");
    // one that was there all along
    const auto kick = tell ("kick pattern");
    wrote (*kick, "Kick steps in");
    CHECK_FALSE (kick->done.joinIntoString (" | ").contains ("Added channel"));
    CHECK (tell ("where is the vocal studio")->say.contains ("vocal studio"));
}

TEST_CASE ("A channel is named after its new sound, unless the name is yours", "[assistant][model]")
{
    const auto named = [] (const juce::var& S, const juce::String& type) { for (auto& c : *js::get (S, "channels").getArray()) if (js::get (c, "type").toString() == type) return js::get (c, "name").toString(); return juce::String(); };
    auto t = tell ("rename the lead to Hook");
    also (*t, "change the hook to a kalimba");
    CHECK (named (t->st.project(), "kalimba") == "Hook");
    model::ProjectState st;
    st.setProject (model::demo());
    js::set (js::get (st.project(), "channels")[0], "name", "Kick 2");
    assistant::Hooks none;
    // (later actions of the same answer still say the old name)
    const auto acts = juce::JSON::parse (R"([{"do":"sound","channel":"Kick 2","sound":"punchy-kick"},{"do":"mix","channel":"Kick 2","volume":0.5}])");
    const auto r = assistant::run (st, *acts.getArray(), none);
    CHECK (r.errors.isEmpty());
    CHECK (js::get (js::get (st.project(), "channels")[0], "name").toString() == "Punchy Kick");
}

TEST_CASE ("Helper replies, printed", "[.helperlines]")
{
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_HELPER_LINES", {})).readLines (lines);
    std::unique_ptr<Told> t;
    for (auto& l : lines) // ("+ " goes on with the conversation)
        if (l.isNotEmpty())
        {
            if (l.startsWith ("+ ") && t != nullptr)
                also (*t, l.substring (2));
            else
                t = tell (l);
            std::cout << "> " << l << "\n   " << t->say.replace ("\n", " ").substring (0, 170) << "\n   [" << t->done.joinIntoString (" | ").substring (0, 200) << "]"
                      << (t->errors.isEmpty() ? juce::String() : " ERRORS " + t->errors.joinIntoString (" | ")) << (t->guide.isEmpty() ? "" : " guide") << "\n";
        }
}

TEST_CASE ("Helper: how long an answer takes", "[.helperspeed]")
{
    // the first time through (nothing compiled yet) and the second, in ms per sentence
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_HELPER_LINES", {})).readLines (lines);
    lines.removeEmptyStrings();
    const auto S = model::demo();
    for (int round = 0; round < 2; ++round)
    {
        double sum = 0, worst = 0;
        juce::String worstLine;
        for (auto& l : lines)
        {
            assistant::forgetTalk();
            juce::Random rnd (1);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            (void) assistant::local (l, S, rnd);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (round == 0 && &l < lines.begin() + 12)
                std::cout << "  " << ms << " ms: " << l << "\n";
            sum += ms;
            if (ms > worst)
            {
                worst = ms;
                worstLine = l;
            }
        }
        std::cout << (round == 0 ? "first: " : "again: ") << sum / lines.size() << " ms on average, at most " << worst << " (" << worstLine << ")\n";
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
    juce::String finished;
    hooks.finish = [&finished] (const juce::var& a) { finished = js::get (a, "loud").toString(); };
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
    CHECK (finished == "loud"); // (the app listens to the song: mix/Finish)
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

TEST_CASE ("The built-in helper understands a wish however it is put", "[assistant][helper][meaning]")
{
    const auto num = [] (Told& t, const char* ch, const char* knob) { return js::toNumber (js::get (t.ch (ch), knob)); };
    const auto fresh = tell ("help");
    // what's wrong, and about whom
    CHECK (num (*tell ("the kick gets lost as soon as the bass comes in"), "Kick", "vol") > num (*fresh, "Kick", "vol"));
    CHECK (num (*tell ("The bass is drowning out the lead whenever they play together."), "Bass", "vol") < num (*fresh, "Bass", "vol"));
    CHECK (num (*tell ("The bass is drowning out the lead whenever they play together."), "Lead", "vol") == num (*fresh, "Lead", "vol"));
    // what's wrong, then what to do: only what to do
    {
        const auto t = tell ("The lead is completely dry at the moment, could it have an echo trailing off behind each note?");
        CHECK (num (*t, "Lead", "dly") > num (*fresh, "Lead", "dly"));
        CHECK (num (*t, "Lead", "rev") == num (*fresh, "Lead", "rev"));
    }
    // two wishes, two channels
    {
        const auto t = tell ("I'd like the pad to sit further back, and the clap could do with being a good deal louder than it is");
        CHECK (num (*t, "Pad", "vol") < num (*fresh, "Pad", "vol"));
        CHECK (num (*t, "Clap", "vol") > num (*fresh, "Clap", "vol"));
    }
    // questions, and sentences that only mention something, change nothing
    for (auto* text : { "is my kick too loud", "What's the actual difference between reverb and delay?", "why is the bass so important in a beat?" })
    {
        INFO (text);
        auto t = tell (text);
        for (auto& kind : t->kinds)
            CHECK (juce::StringArray { "guide", "open", "lesson" }.contains (kind));
    }
    CHECK (tell ("What's the actual difference between reverb and delay?")->say.containsIgnoreCase ("in short"));
    // a sound that isn't there is no reason to touch another
    CHECK (js::truthy (tell ("take the snare out and put a clap there instead")->ch ("Clap")));
}

TEST_CASE ("Channels can stay out of a part of the song", "[assistant][meaning]")
{
    model::ProjectState st;
    st.setProject (model::demo());
    const auto id = [&st] (const char* name) { return js::get (model::findCh (st.project(), name), "id").toString(); };
    // where in the song a channel plays, in steps
    const auto where = [&st] (const juce::String& ch)
    {
        std::set<int> at;
        for (auto& k : *js::get (st.project(), "clips").getArray())
        {
            const auto p = model::findPat (st.project(), js::get (k, "p"));
            const auto* steps = js::get (js::get (js::get (p, "data"), ch), "steps").getArray();
            const int s = static_cast<int> (js::toNumber (js::get (k, "s"))), n = static_cast<int> (model::clipLen (st.project(), k)), len = static_cast<int> (js::toNumber (js::get (p, "len")));
            const int off = js::isNullish (js::get (k, "off")) ? 0 : static_cast<int> (js::toNumber (js::get (k, "off")));
            for (int i = 0; steps != nullptr && i < n; ++i)
                if (js::toNumber ((*steps)[(i + off) % len]) > 0)
                    at.insert (s + i);
        }
        return at;
    };
    const auto kick = id ("Kick"), clap = id ("Clap");
    const auto kicks = where (kick), claps = where (clap);
    REQUIRE (kicks.size() > 4);
    assistant::Hooks hooks;
    // from the middle of a clip to the middle of another
    const auto r = assistant::run (st, { js::obj ({ { "do", "leaveOut" }, { "channels", juce::Array<juce::var> { kick } }, { "from", 2 }, { "to", 4 } }) }, hooks);
    CHECK (r.errors.isEmpty());
    std::set<int> left;
    for (int s : kicks)
        if (s < 16 || s >= 48)
            left.insert (s);
    CHECK (left.size() < kicks.size());
    CHECK (where (kick) == left);
    CHECK (where (clap) == claps); // the rest plays as before
    st.restore (r.before);
    CHECK (where (kick) == kicks);
    // said in words
    const auto said = tell ("I want the drums to be silent for one bar right before the end");
    CHECK (said->kinds.contains ("leaveOut"));
    CHECK (tell ("the lead should wait until bar 8 of the song before it comes in")->kinds.contains ("leaveOut"));
}
