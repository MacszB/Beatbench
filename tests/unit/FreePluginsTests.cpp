#include "assistant/Helper.h"
#include "io/PluginInstall.h"
#include "model/FreePlugins.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <thread>

using bb::model::FreePlugins;

TEST_CASE ("Free plug-ins: the library is complete and its picks exist", "[plugins][free]")
{
    const auto& lib = FreePlugins::builtIn();
    CHECK (lib.all().size() > 500);
    CHECK (lib.sets().size() >= 30);
    juce::StringArray ids;
    int installs = 0;
    for (auto& p : lib.all())
    {
        INFO (p.id);
        CHECK_FALSE (ids.contains (p.id));
        ids.add (p.id);
        CHECK (p.name.isNotEmpty());
        CHECK (p.maker.isNotEmpty());
        CHECK (p.what.isNotEmpty());
        CHECK (p.page.startsWith ("https://"));
        CHECK (lib.kinds().contains (p.kind));
        CHECK_FALSE (p.accountText().isEmpty());
        if (p.canInstall())
        {
            ++installs;
            CHECK (p.url.startsWith ("https://github.com/"));
            CHECK (p.sha256.length() == 64);
            CHECK (p.bytes > 1000);
            CHECK (p.license.isNotEmpty()); // (only open-source ones)
        }
    }
    CHECK (installs >= 50);
    for (auto& s : lib.sets())
    {
        INFO (s.id);
        CHECK (s.picks.size() >= 7);
        juce::StringArray seen;
        for (auto& k : s.picks)
        {
            INFO (k.id);
            CHECK (lib.find (k.id) != nullptr);
            CHECK (k.why.isNotEmpty());
            CHECK_FALSE (seen.contains (k.id));
            seen.add (k.id);
        }
    }
}

TEST_CASE ("Free plug-ins: search, genres in a sentence and installed names", "[plugins][free]")
{
    const auto& lib = FreePlugins::builtIn();
    REQUIRE_FALSE (lib.search ("dexed").empty());
    CHECK (lib.search ("dexed").front()->id == "dexed");
    for (auto* p : lib.search ({}, "reverb", "ambient"))
    {
        CHECK (p->kind == "reverb");
        CHECK ((p->genres.contains ("ambient") || p->genres.contains ("all")));
    }
    CHECK (lib.search ("tape echo").size() >= 2);
    CHECK (lib.search ("zzzz nothing").empty());
    const auto in = [&lib] (const char* s) { const auto* g = lib.setIn (s); return g != nullptr ? g->id : juce::String(); };
    CHECK (in ("which plugins should I use for drill?") == "drill");
    CHECK (in ("best free vsts for drum and bass") == "dnb");
    CHECK (in ("plugins for lofi hip hop") == "lofi");
    CHECK (in ("plugins for R&B") == "rnb");
    CHECK (in ("plugins for mixing") == "start");
    CHECK (in ("plugins for vocals") == "vocals");
    CHECK (in ("plugins").isEmpty());
    CHECK (lib.find ("dexed")->isCalled ("Dexed", "Digital Suburban"));
    CHECK_FALSE (lib.find ("dexed")->isCalled ("Surge XT", "Surge Synth Team"));
    CHECK_FALSE (lib.find ("socalabs-compressor")->isCalled ("Compressor", "Kilohearts"));
}

namespace
{
juce::MemoryBlock exe (juce::uint16 machine)
{
    juce::MemoryBlock b (600, true);
    auto* d = static_cast<juce::uint8*> (b.getData());
    d[0] = 'M', d[1] = 'Z', d[0x3c] = 0x80, d[0x80] = 'P', d[0x81] = 'E', d[0x84] = static_cast<juce::uint8> (machine & 255), d[0x85] = static_cast<juce::uint8> (machine >> 8);
    return b;
}
juce::File zipOf (const juce::File& dir, std::vector<std::pair<juce::String, juce::MemoryBlock>> files)
{
    juce::ZipFile::Builder z;
    for (auto& [name, data] : files)
        z.addEntry (std::make_unique<juce::MemoryInputStream> (data, true), 6, name, juce::Time::getCurrentTime());
    const auto f = dir.getNonexistentChildFile ("t", ".zip");
    juce::FileOutputStream out (f);
    z.writeToStream (out, nullptr);
    return f;
}
} // namespace

TEST_CASE ("Free plug-ins: only Windows plug-ins are unpacked, and only into their folder", "[plugins][free]")
{
    const auto dir = juce::File::createTempFile ("bbplug");
    REQUIRE (dir.createDirectory().wasOk());
    const auto to = dir.getChildFile ("VST3");
    const auto text = juce::MemoryBlock ("hello", 5);
    juce::Array<juce::File> got;
    REQUIRE (bb::io::unpackPlugins (zipOf (dir, { { "App/readme.txt", text }, { "App/setup.exe", exe (0x8664) }, { "App/VST3/One.vst3", exe (0x8664) },
                                                  { "App/Two.vst3/Contents/x86_64-win/Two.vst3", exe (0x8664) }, { "App/Two.vst3/Contents/Resources/moduleinfo.json", text },
                                                  { "Mac/Three.vst3/Contents/MacOS/Three", text }, { "Old/Four.vst3", exe (0x14c) }, { "__MACOSX/Five.vst3", exe (0x8664) } }), to, got).wasOk());
    CHECK (got.size() == 2);
    CHECK (to.getChildFile ("One.vst3").existsAsFile());
    CHECK (to.getChildFile ("Two.vst3/Contents/Resources/moduleinfo.json").loadFileAsString() == "hello");
    CHECK (to.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 2);
    // again: replaced
    got.clear();
    CHECK (bb::io::unpackPlugins (zipOf (dir, { { "One.vst3", exe (0x8664) } }), to, got).wasOk());
    CHECK (to.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 2);
    // a path that climbs out of the folder is left alone
    got.clear();
    CHECK (bb::io::unpackPlugins (zipOf (dir, { { "../../Bad.vst3", exe (0x8664) }, { "C:/Bad.vst3", exe (0x8664) }, { "Bad.vst3/../../x.vst3", exe (0x8664) } }), to, got).failed());
    CHECK (bb::io::unpackPlugins (zipOf (dir, { { "a.txt", text } }), to, got).failed());
    CHECK (to.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 2);
    dir.deleteRecursively();
}

// BB_PLUGIN_ZIPS=<folder>: downloads every plug-in Beatbench offers to install and unpacks it there (minutes, 400 MB)
TEST_CASE ("Free plug-ins: every install works", "[.plugininstall]")
{
    const juce::File dir (juce::SystemStats::getEnvironmentVariable ("BB_PLUGIN_ZIPS", {}));
    REQUIRE (dir.isDirectory());
    std::vector<const bb::model::FreePlugin*> todo;
    for (auto& p : FreePlugins::builtIn().all())
        if (p.canInstall())
            todo.push_back (&p);
    std::vector<juce::String> said (todo.size());
    std::atomic<size_t> next { 0 };
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t)
        ts.emplace_back ([&]
        {
            for (size_t i = next++; i < todo.size(); i = next++)
            {
                std::atomic<bool> stop { false };
                juce::Array<juce::File> got;
                const auto r = bb::io::installPlugin ({ todo[i]->url, todo[i]->sha256, todo[i]->bytes }, dir.getChildFile (todo[i]->id), stop, [] (double, bool) {}, got);
                said[i] = r.wasOk() ? juce::String() : todo[i]->id + ": " + r.getErrorMessage();
            }
        });
    for (auto& t : ts)
        t.join();
    for (auto& s : said)
        CHECK (s == juce::String());
}

TEST_CASE ("Free plug-ins: the helper recommends them, and other questions stay as they were", "[plugins][free][assistant]")
{
    namespace assistant = bb::assistant;
    juce::Random rnd (1);
    const auto S = bb::model::demo();
    const auto set = [&] (const char* q)
    {
        const auto r = assistant::local (q, S, rnd);
        for (auto& a : r.actions)
            if (bb::js::get (a, "do").toString() == "plugins")
                return "set:" + bb::js::get (a, "set").toString() + bb::js::get (a, "search").toString();
        return juce::String ("no");
    };
    CHECK (set ("which plugins should i use for drill?") == "set:drill");
    CHECK (set ("what vsts are good for house music") == "set:house");
    CHECK (set ("best free plugins for vocals") == "set:vocals");
    CHECK (set ("recommend some free plugins") == "set:start");
    CHECK (set ("find me a free reverb") == "set:reverb");
    CHECK (set ("a good free reverb plugin for ambient") == "set:reverb");
    CHECK (set ("free plugins") == "set:start");
    CHECK (set ("what is a vst?") == "no");
    CHECK (set ("how do i add a plugin to a channel") == "no");
    CHECK (set ("scan for plugins") == "no");
    CHECK (set ("add reverb to the snare") == "no");
    CHECK (set ("which reverb setting is best for a snare") == "no");
    CHECK (set ("make a drill beat") == "no");
}
