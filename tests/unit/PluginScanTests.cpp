#include "plugins/PluginScan.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb::plugins;

namespace
{
juce::File testPlugin (const char* target, const char* name)
{
    return juce::File (BB_TEST_PLUGINS_DIR).getChildFile (juce::String (target) + "_artefacts").getChildFile ("Release").getChildFile ("VST3").getChildFile (juce::String (name) + ".vst3");
}
} // namespace

TEST_CASE ("VST3: the scanner finds the test plug-ins and survives one that crashes", "[plugins]")
{
    const juce::File helper (BB_PLUGIN_SCAN_EXE);
    REQUIRE (helper.existsAsFile());
    const auto synth = testPlugin ("bb-test-synth", "BB Test Synth"), gain = testPlugin ("bb-test-gain", "BB Test Gain"),
               crash = testPlugin ("bb-test-crash", "BB Test Crash");
    REQUIRE (synth.exists());

    auto s = scanInHelper (helper, synth.getFullPathName());
    REQUIRE_FALSE (s.broken);
    REQUIRE (s.found.size() == 1);
    CHECK (s.found[0].name == "BB Test Synth");
    CHECK (s.found[0].isInstrument);
    CHECK (s.found[0].pluginFormatName == "VST3");

    auto g = scanInHelper (helper, gain.getFullPathName());
    REQUIRE_FALSE (g.broken);
    REQUIRE (g.found.size() == 1);
    CHECK_FALSE (g.found[0].isInstrument);

    // the crash happens in the helper: marked broken, and this process is fine
    auto c = scanInHelper (helper, crash.getFullPathName());
    CHECK (c.broken);
    CHECK (c.found.empty());
    INFO ("why: " << c.why);
    CHECK (c.why.isNotEmpty());

    // the catalogue: a folder holding all three, kept in a file and read back
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bb-plugin-scan-test");
    dir.deleteRecursively();
    dir.createDirectory();
    for (auto& f : { synth, gain, crash })
        f.copyDirectoryTo (dir.getChildFile (f.getFileName()));
    const auto store = dir.getChildFile ("plugins.xml");
    {
        Catalog cat (store);
        int calls = 0;
        CHECK (cat.rescan (helper, juce::StringArray (dir.getFullPathName()), true, [&] (int, int, const juce::String&) { ++calls; }) == 2);
        CHECK (calls == 4); // three files, then done
        CHECK (cat.instruments().size() == 1);
        CHECK (cat.effects().size() == 1);
        CHECK (cat.broken().size() == 1);
        // nothing changed: a quick rescan loads nothing again
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        CHECK (cat.rescan (helper, juce::StringArray (dir.getFullPathName()), false) == 2);
        CHECK (juce::Time::getMillisecondCounterHiRes() - t0 < 2000);
    }
    Catalog again (store);
    again.load();
    CHECK (again.list().getNumTypes() == 2);
    CHECK (again.broken().size() == 1);
    const auto id = again.instruments().front().createIdentifierString();
    REQUIRE (again.find (id).has_value());
    CHECK (again.find (id)->name == "BB Test Synth");
    dir.deleteRecursively();
}
