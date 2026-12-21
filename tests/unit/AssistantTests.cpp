#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "assistant/Prompt.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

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
