#include "engine/LinkedPlugins.h"
#include "model/EffectPlaces.h"
#include "model/PatternMix.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

TEST_CASE ("Plug-in effects: one effect on the channels that are picked", "[pluginfx]")
{
    auto S = model::demo();
    const auto id = [&] (int i) { return js::get (js::get (S, "channels")[i], "id").toString(); };
    const auto size = [&] (const juce::String& strip) { const auto l = model::effectList (S, strip); return l.isArray() ? l.size() : 0; };
    model::addEffectTo (S, id (0), js::obj ({ { "uid", "first" }, { "id", "x" }, { "name", "Reverb" }, { "state", "abc" }, { "bypass", false } }));
    CHECK (model::effectPlaces (S, "first").size() == 1);

    model::placeEffect (S, "first", { id (0), id (2), "master" }, true);
    CHECK (model::effectPlaces (S, "first").size() == 3);
    CHECK (size (id (0)) == 1);
    CHECK (size (id (1)) == 0);
    CHECK (size (id (2)) == 1);
    REQUIRE (size ("master") == 1);
    const auto onSong = model::effectList (S, "master")[0];
    CHECK (js::get (onSong, "state").toString() == "abc");
    CHECK (js::get (onSong, "uid").toString() != "first");
    CHECK (js::truthy (js::get (onSong, "linked")));

    // from another of its places: taken off the first one
    const auto uid = js::get (onSong, "uid").toString();
    model::placeEffect (S, uid, { "master", id (1) }, false);
    CHECK (size (id (0)) == 0);
    CHECK (size (id (2)) == 0);
    CHECK (size (id (1)) == 1);
    CHECK (model::effectPlaces (S, uid).size() == 2);
    CHECK_FALSE (js::truthy (js::get (model::effectSlot (S, uid), "linked")));
    model::placeEffect (S, uid, {}, false); // nowhere: that is what Remove is for
    CHECK (model::effectPlaces (S, uid).size() == 2);

    // a cloned channel's effects get ids of their own
    model::addEffectTo (S, id (3), js::obj ({ { "uid", "own" }, { "id", "y" }, { "name", "Gate" } }));
    model::addEffectTo (S, id (4), js::obj ({ { "uid", "own" }, { "id", "y" }, { "name", "Gate" } }));
    CHECK (model::ownEffectIds (S));
    CHECK_FALSE (model::ownEffectIds (S));
    CHECK (model::effectPlaces (S, "own").size() == 1);
}

TEST_CASE ("Plug-in effects: what one affects, in plain words", "[pluginfx]")
{
    using enum model::EffectScope;
    auto S = model::demo();
    const auto chan = [&] (int i) { return js::get (S, "channels")[i]; };
    const auto id = [&] (int i) { return js::get (chan (i), "id").toString(); };
    const auto name = [&] (int i) { return js::get (chan (i), "name").toString(); };
    auto other = model::mkPat ("Chorus");
    js::get (S, "patterns").getArray()->add (other);
    const auto first = js::get (js::get (S, "patterns")[0], "id").toString(), chorus = js::get (other, "id").toString();
    js::set (S, "cur", chorus);
    const auto on = [&] (const juce::String& strip) { const auto l = model::effectList (S, strip); return l.isArray() ? l.size() : 0; };
    model::addEffectTo (S, id (0), js::obj ({ { "uid", "u" }, { "id", "x" }, { "name", "Echo" }, { "state", "abc" }, { "bypass", false } }));
    CHECK (model::effectAffects (S, "u").scope == everyPattern);
    CHECK (model::affectsText (S, "u") == "only " + name (0));

    // only in the open pattern: the same effect, with its own settings, and the others go without
    auto uid = model::setEffectScope (S, "u", thisPattern, { id (0) }, true);
    CHECK (uid == "u");
    CHECK (on (id (0)) == 0);
    CHECK (on (id (0) + "@" + chorus) == 1);
    CHECK (js::get (model::effectSlot (S, uid), "state").toString() == "abc");
    CHECK (model::effectAffects (S, uid).scope == thisPattern);
    CHECK (model::affectsText (S, uid) == "only " + name (0) + ", in Chorus");
    // (another pattern is open, and the chooser is asked about this one: it stays where it is)
    js::set (S, "cur", first);
    CHECK (model::setEffectScope (S, uid, thisPattern, { id (0) }, true, chorus) == uid);
    CHECK (model::affectsText (S, uid) == "only " + name (0) + ", in Chorus");

    // everywhere again: in the shared mix and in the pattern's own, once each
    uid = model::setEffectScope (S, uid, everyPattern, { id (0) }, true);
    CHECK (on (id (0)) == 1);
    CHECK (on (id (0) + "@" + chorus) == 1);
    CHECK (model::affectsText (S, uid) == "only " + name (0));

    uid = model::setEffectScope (S, uid, several, { id (0), id (2) }, true);
    CHECK (model::effectAffects (S, uid).channels.size() == 2);
    CHECK (model::affectsText (S, uid) == name (0) + " and " + name (2));
    CHECK (on (id (0) + "@" + chorus) == 1);
    uid = model::setEffectScope (S, uid, several, { "master", id (2) }, true);
    CHECK (model::affectsText (S, uid) == "the whole song and " + name (2));

    uid = model::setEffectScope (S, uid, song, {}, true);
    CHECK (model::affectsText (S, uid) == "the whole song");
    CHECK (on ("master") == 1);
    CHECK (on (id (2)) == 0);
    CHECK (model::setEffectScope (S, uid, several, {}, true) == uid); // nothing picked: nothing changes
    CHECK (on ("master") == 1);
    // from the song to one sound
    uid = model::setEffectScope (S, uid, everyPattern, { id (1) }, true);
    CHECK (on ("master") == 0);
    CHECK (model::affectsText (S, uid) == "only " + name (1));
}

namespace
{
struct Knobs final : juce::AudioProcessor
{
    Knobs() { addParameter (amount = new juce::AudioParameterFloat (juce::ParameterID ("a", 1), "Amount", 0.0f, 1.0f, .5f)); }
    const juce::String getName() const override { return "Knobs"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override { m.replaceAll (sample.toRawUTF8(), sample.getNumBytesAsUTF8()); }
    void setStateInformation (const void* d, int n) override { sample = juce::String::fromUTF8 (static_cast<const char*> (d), n); }
    juce::AudioParameterFloat* amount;
    juce::String sample { "none" };
};
} // namespace

TEST_CASE ("Plug-in effects: set alike, a knob in one turns in the others", "[pluginfx]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    auto a = std::make_shared<Knobs>(), b = std::make_shared<Knobs>(), c = std::make_shared<Knobs>();
    engine::LinkedPlugins links;
    links.set ({ { "one", a.get(), a }, { "one", b.get(), b }, { "two", c.get(), c } });
    a->amount->setValueNotifyingHost (.8f);
    links.flushForTest();
    CHECK (std::abs (b->amount->get() - .8f) < 1e-5f);
    CHECK (std::abs (c->amount->get() - .5f) < 1e-5f); // another effect
    b->amount->setValueNotifyingHost (.2f);
    links.flushForTest();
    CHECK (std::abs (a->amount->get() - .2f) < 1e-5f);
    a->sample = "a kick";
    links.copyAll (*a);
    CHECK (b->sample == "a kick");
    CHECK (c->sample == "none");
    links.set ({}); // each by itself again
    a->amount->setValueNotifyingHost (1.0f);
    links.flushForTest();
    CHECK (std::abs (b->amount->get() - .2f) < 1e-5f);
}
