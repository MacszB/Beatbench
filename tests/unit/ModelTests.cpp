#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

// Golden fixtures come from the web app's own core.js (tools/make-model-fixtures.mjs).
namespace
{
juce::String fixture (const char* name)
{
    return juce::File (BB_FIXTURES_DIR).getChildFile ("model").getChildFile (name).loadFileAsString();
}

juce::var parsed (const juce::String& text)
{
    juce::var v;
    const auto result = bb::js::parseJson (text, v);
    INFO (result.getErrorMessage());
    REQUIRE (result.wasOk());
    return v;
}

// Random ids differ between runs: rename them #0, #1, ... in order of first use.
juce::String withNumberedIds (const juce::var& project)
{
    using bb::js::get;
    juce::StringArray ids;
    for (auto* list : { "channels", "patterns", "autos" })
        if (auto* items = get (project, list).getArray())
            for (auto& item : *items)
                ids.addIfNotAlreadyThere (get (item, "id").toString());

    auto text = bb::js::toJson (project);
    for (int i = 0; i < ids.size(); ++i)
        text = text.replace ("\"" + ids[i] + "\"", "\"#" + juce::String (i) + "\"");
    return text;
}
} // namespace

TEST_CASE ("migrate() matches the web app on old and odd projects", "[model][migrate]")
{
    const auto cases = parsed (fixture ("migrate-cases.json"));
    REQUIRE (cases.size() >= 8);
    for (auto& c : *cases.getArray())
    {
        INFO (bb::js::get (c, "name").toString());
        const auto input = bb::js::deepCopy (bb::js::get (c, "input"));
        const auto expected = bb::js::get (c, "expected");
        const auto result = bb::model::migrate (input);

        juce::String where;
        CHECK (bb::js::deepEqual (result, expected, &where));
        INFO ("first difference: " << where);
        CHECK (bb::js::toJson (result) == bb::js::toJson (expected)); // key order too
    }
}

TEST_CASE ("migrate() refuses what is not a project", "[model][migrate]")
{
    CHECK (bb::model::migrate (juce::var()).isVoid());
    CHECK (bb::model::migrate (parsed ("{\"channels\":[],\"patterns\":[],\"clips\":[]}")).isVoid());
    CHECK (bb::model::migrate (parsed ("{\"channels\":[],\"patterns\":[{}]}")).isVoid());
    CHECK (bb::model::migrate (parsed ("[1,2]")).isVoid());
}

TEST_CASE ("demo() builds the web app's demo song", "[model][demo]")
{
    const auto expected = parsed (fixture ("demo.min.json"));
    CHECK (withNumberedIds (bb::model::demo()) == withNumberedIds (expected));
}

TEST_CASE ("The built-in sound catalog is the web app's B.SOUNDS", "[model][sounds]")
{
    const auto ids = parsed (fixture ("sound-ids.json"));
    const auto& all = bb::model::SoundCatalog::builtIn().all();
    REQUIRE (static_cast<int> (all.size()) > ids.size()); // then the recorded ones and the vocals (native only)
    for (size_t i = 0; i < all.size(); ++i)
        CHECK ((all[i].engine == "real") == (static_cast<int> (i) >= ids.size()));
    for (int i = 0; i < ids.size(); ++i)
        CHECK (all[static_cast<size_t> (i)].id == ids[i].toString());

    const auto& sounds = bb::model::SoundCatalog::builtIn();
    REQUIRE (sounds.find ("kick") != nullptr);
    CHECK (sounds.find ("kick")->legacy());
    CHECK (bb::model::rootOf (bb::model::mkCh ("supersaw-lead")) == 72);
    CHECK (bb::js::get (bb::model::mkCh ("supersaw-lead"), "rev") == juce::var (.25)); // its `def`
    CHECK (bb::js::get (bb::model::mkCh ("no-such-sound"), "name").toString() == "Lead");
}

TEST_CASE ("blank(), cell() and the channel factories", "[model]")
{
    using bb::js::get;
    const auto p = bb::model::blank (32, 300);
    CHECK (static_cast<double> (get (p, "bpm")) == 240.0);
    CHECK (get (p, "channels").size() == 4);
    CHECK (static_cast<double> (get (get (p, "patterns")[0], "len")) == 32.0);
    CHECK (get (p, "tracks").size() == 8);

    auto pat = bb::model::mkPat ("P", 4);
    auto c = bb::model::cell (pat, "x");
    CHECK (bb::js::toJson (c) == "{\"steps\":[0,0,0,0],\"notes\":[]}");
    bb::js::set (pat, "len", 2.0);
    CHECK (bb::js::toJson (bb::model::cell (pat, "x")) == "{\"steps\":[0,0],\"notes\":[]}");

    const auto vocal = bb::model::mkVocal();
    CHECK (get (get (get (vocal, "vox"), "clean"), "on") == juce::var (true));
    CHECK_FALSE (bb::js::has (get (vocal, "vox"), "track"));
    const auto sampler = bb::model::mkSampler ("abc", "Loop");
    CHECK (get (get (sampler, "smp"), "name").toString() == "Loop");
    CHECK (bb::model::rootOf (sampler) == 60);
    CHECK (bb::model::nid().length() == 8);
    CHECK (bb::model::nid() != bb::model::nid());
}

TEST_CASE ("Project files open as the web app opens them", "[model][file]")
{
    bb::model::ProjectFile file;
    REQUIRE (bb::model::readProjectText (fixture ("demo.min.json"), file).wasOk());
    CHECK (file.bundle.isVoid());
    CHECK (bb::model::projectToJson (file.project) == fixture ("demo.min.json").trimEnd()); // round trip

    const auto bundle = "{\"beatbench\":2,\"id\":\"x\",\"project\":" + fixture ("demo.min.json").trimEnd()
                      + ",\"takes\":[],\"samples\":[],\"presets\":{\"voc\":[],\"asc\":[]}}";
    REQUIRE (bb::model::readProjectText (bundle, file).wasOk());
    CHECK (bb::js::has (file.bundle, "takes"));
    CHECK_FALSE (bb::js::has (file.bundle, "project"));
    CHECK (bb::model::projectToJson (file.project) == fixture ("demo.min.json").trimEnd());

    CHECK (bb::model::readProjectText ("not json", file).getErrorMessage() == "Could not read that file.");
    CHECK (bb::model::readProjectText ("{\"a\":1}", file).getErrorMessage() == "That does not look like a Beatbench project.");
}

TEST_CASE ("SoundCatalog: categories, category lists, search and grooves", "[model][sounds]")
{
    const auto& c = bb::model::SoundCatalog::builtIn();
    REQUIRE (c.categories().size() == 22); // the web app's 20, Vocal Words and Vocal Chops
    CHECK (c.categories().front().name == "Kicks");
    CHECK (c.categories().front().color == "#f0717d");
    size_t total = 0;
    for (auto& cat : c.categories())
        total += c.inCategory (cat.name).size();
    CHECK (total == c.all().size());
    const auto hits = c.search ("808");
    REQUIRE_FALSE (hits.empty());
    CHECK (hits.front()->name.contains ("808"));
    CHECK (c.search ("dark kick").size() >= 1);
    CHECK (bb::model::SoundCatalog::builtInGrooves().size() == 8);
    CHECK (bb::model::SoundCatalog::builtInGrooves().front().name == "Four on the floor");
}

#include "model/Settings.h"

TEST_CASE ("Settings: defaults from the web app, saved values, resets", "[model][settings]")
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bb-settings-test.json");
    file.deleteFile();
    {
        bb::model::Settings s (file);
        CHECK (s.get ("accent").toString() == "mint");
        CHECK (s.get ("tips").toString() == "bar");
        CHECK (static_cast<double> (s.get ("metroVol")) == 0.7);
        CHECK (s.sections().size() == 11); // the web app's 10 and Plug-ins (native only)
        CHECK (s.items().size() == 47); // the web app's and "Look for updates" (native only)
        CHECK_FALSE (static_cast<bool> (s.get ("updates"))); // off until it is asked for (PRIVACY.md)
        CHECK (s.accents().size() == 5);
        CHECK (s.accentColour() == "#5fd6bd");
        juce::String changed;
        s.onChange = [&changed] (const juce::String& k) { changed = k; };
        s.set ("accent", "violet");
        CHECK (changed == "accent");
        CHECK (s.accentColour() == "#a78bfa");
    }
    {
        bb::model::Settings s (file); // the saved value comes back
        CHECK (s.get ("accent").toString() == "violet");
        s.resetAll();
        CHECK (s.get ("accent").toString() == "mint");
    }
    const bb::model::Settings fresh;
    const auto& items = fresh.items();
    const auto vol = std::find_if (items.begin(), items.end(), [] (auto& i) { return i.key == "metroVol"; });
    REQUIRE (vol != items.end());
    CHECK (bb::model::Settings::format (*vol, 0.7) == "70%");
    file.deleteFile();
}

#include "model/ProjectState.h"

TEST_CASE ("ProjectState: undo and redo as the web app (snapshots, gestures, no-op steps)", "[model][undo]")
{
    bb::model::ProjectState st;
    int changes = 0;
    st.onChange = [&changes] { ++changes; };
    const auto bpm = [&st] { return static_cast<double> (bb::js::get (st.project(), "bpm")); };
    const double start = bpm();

    // a gesture: several changes, one undo step
    st.beginGesture();
    bb::js::set (st.project(), "bpm", 100.0);
    st.beginGesture();
    bb::js::set (st.project(), "bpm", 101.0);
    st.endGesture();
    CHECK (st.undoSteps() == 1);

    // a click that changed nothing is skipped
    st.commit();
    CHECK (st.undo());
    CHECK (bpm() == start);
    CHECK (st.redo());
    CHECK (bpm() == 101.0);
    CHECK (st.undo());
    CHECK_FALSE (st.undo()); // nothing left
    CHECK (changes == 3);

    // a new change clears redo; the limit drops the oldest
    st.setUndoLimit (2);
    for (double b : { 90.0, 91.0, 92.0 })
    {
        st.commit();
        bb::js::set (st.project(), "bpm", b);
    }
    CHECK (st.undoSteps() == 2);
    CHECK_FALSE (st.redo());
}

TEST_CASE ("the sound search finds what the web app's finds, in the same order", "[model]")
{
    const auto f = juce::File (BB_FIXTURES_DIR).getChildFile ("search.json");
    const auto d = juce::JSON::parse (f);
    REQUIRE (d["queries"].isArray());
    int same = 0, total = 0;
    for (auto& q : *d["queries"].getArray())
    {
        juce::StringArray want, got;
        for (auto& id : *q["ids"].getArray())
            want.add (id.toString());
        for (auto* s : bb::model::SoundCatalog::builtIn().search (q["q"].toString(), 12, bb::model::SoundNature::synthetic))
            got.add (s->id);
        ++total;
        if (want == got)
            ++same;
        else
            UNSCOPED_INFO (q["q"].toString() << ": web " << want.joinIntoString (",") << " / native " << got.joinIntoString (","));
    }
    CHECK (same == total);
}

TEST_CASE ("localPos: where the current pattern is playing (rack.js localStep)", "[model]")
{
    using namespace bb;
    auto S = model::blank (16, 120);
    const auto pid = js::get (S, "cur");
    // pattern mode wraps into the pattern, the fraction kept
    CHECK (model::localPos (S, 5.25) == 5.25);
    CHECK (model::localPos (S, 37.5) == 5.5);
    CHECK (model::localPos (S, -.25) == 15.75); // just before the wrap (the heard step lags the scheduled one)
    // song mode: through the clip under the playhead; a clip without off starts at its pattern's start
    js::set (S, "mode", "song");
    auto* clips = js::get (S, "clips").getArray();
    clips->add (js::obj ({ { "t", 0.0 }, { "s", 32.0 }, { "p", pid } }));
    clips->add (js::obj ({ { "t", 1.0 }, { "s", 64.0 }, { "p", pid }, { "off", 4.0 }, { "len", 8.0 } }));
    CHECK (model::localPos (S, 10) == -1);    // no clip of this pattern there
    CHECK (model::localPos (S, 40.5) == 8.5); // (k.off || 0)
    CHECK (model::localPos (S, 66) == 6);     // off 4 + 2
    CHECK (model::localPos (S, 72) == -1);    // past the trimmed clip
}

TEST_CASE ("migrate keeps plug-in channels and audio tracks (and repairs ones saved as Lead)", "[model]")
{
    using namespace bb;
    auto S = model::blank (16, 120);
    auto* chans = js::get (S, "channels").getArray();
    auto plug = model::mkSampler ({}, "Surge XT");
    js::set (plug, "type", "vst3");
    js::set (plug, "plug", js::obj ({ { "id", "VST3-Surge" }, { "name", "Surge XT" } }));
    chans->add (plug);
    chans->add (model::mkAudio ("Guitar"));
    auto broken = js::deepCopy (plug); // saved by the old migrate: a Lead with a plug-in
    js::set (broken, "type", "lead");
    chans->add (broken);
    auto brokenAudio = model::mkAudio ("Bass DI");
    js::set (brokenAudio, "type", "lead");
    chans->add (brokenAudio);
    model::ProjectFile pf;
    REQUIRE (model::readProjectText (model::projectToJson (S), pf).wasOk());
    const auto c = js::get (pf.project, "channels");
    const int n = c.size();
    CHECK (js::get (c[n - 4], "type").toString() == "vst3");
    CHECK (js::get (c[n - 3], "type").toString() == "audio");
    CHECK (js::get (c[n - 2], "type").toString() == "vst3");
    CHECK (js::get (c[n - 1], "type").toString() == "audio");
    CHECK (js::get (c[0], "type").toString() == "kick"); // the rest as before
}
