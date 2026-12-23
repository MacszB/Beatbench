#include "io/KitImport.h"
#include "model/Battle.h"

#include <catch2/catch_test_macros.hpp>

using namespace bb;

namespace
{
juce::File tempDir (const char* name)
{
    const auto d = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile (name, {});
    d.createDirectory();
    return d;
}

void addTo (juce::ZipFile::Builder& zip, const juce::String& path, const juce::String& text)
{
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 5, path, juce::Time::getCurrentTime());
}
} // namespace

TEST_CASE ("A battle's sounds stay until it is finished", "[battle]")
{
    const auto dir = tempDir ("bb-battle-test");
    {
        model::Battle b;
        b.load (dir);
        CHECK (! b.isOn());
        CHECK (b.finish() == 0);
        b.start();
        const auto kit = b.sounds().newFolder ({}, "Trap kit");
        b.sounds().addItem ("sm1", "Kicks 1", kit, .5, 1);
        b.sounds().addItem ("sm2", "808s 1", kit, 1, 1);
        b.brought ("sm1");
        b.brought ("sm2");
        b.take ("kit.zip|1|2");
    }
    model::Battle b;
    b.load (dir); // (after a restart)
    CHECK (b.isOn());
    CHECK (b.taken ("kit.zip|1|2"));
    CHECK (b.sounds().count ({}) == 2);
    CHECK (b.leftovers ([] (const juce::String&) { return false; }).isEmpty()); // still on: nothing goes

    CHECK (b.finish() == 2);
    CHECK (! b.isOn());
    CHECK (b.sounds().allItems().empty());
    CHECK (b.sounds().allFolders().empty());
    CHECK (b.undoFinish());
    CHECK (b.sounds().count ({}) == 2);
    CHECK (b.taken ("kit.zip|1|2"));
    CHECK (b.finish() == 2);

    // the song uses one of them: only the other goes, and the first when the song is done with it
    CHECK (b.leftovers ([] (const juce::String& s) { return s == "sm1"; }) == juce::StringArray ("sm2"));
    CHECK (b.leftovers ([] (const juce::String&) { return false; }) == juce::StringArray ("sm1"));
    CHECK (b.leftovers ([] (const juce::String&) { return false; }).isEmpty());
    dir.deleteRecursively();
}

TEST_CASE ("A kit is unpacked by its sounds only, under safe names", "[battle]")
{
    const auto dir = tempDir ("bb-kit-test");
    const auto file = dir.getChildFile ("beat_battle_brazilian_funk_kit (1).zip");
    {
        juce::ZipFile::Builder zip;
        addTo (zip, "beat_battle_brazilian_funk_kit/kicks_1.mp3", "a");
        addTo (zip, "beat_battle_brazilian_funk_kit/../../../evil.wav", "b");
        addTo (zip, "beat_battle_brazilian_funk_kit/readme.txt", "c");
        addTo (zip, "beat_battle_brazilian_funk_kit/run.exe", "d");
        addTo (zip, "__MACOSX/._kicks_1.mp3", "e");
        juce::FileOutputStream os (file);
        CHECK (zip.writeToStream (os, nullptr));
    }
    CHECK (io::isBattleKit (file));
    CHECK (io::kitNameFor (file) == "Brazilian funk kit");
    CHECK (io::kitNameFor (dir.getChildFile ("beat_battle_trap_kit.zip")) == "Trap kit");
    CHECK (io::kitNameFor (dir.getChildFile ("my drums.zip")) == "My drums");
    const auto to = dir.getChildFile ("out");
    std::vector<juce::File> got;
    CHECK (io::unpackSounds (file, to, got).wasOk());
    CHECK (got.size() == 2);
    for (auto& f : got)
        CHECK (f.getParentDirectory() == to);
    CHECK (! dir.getParentDirectory().getChildFile ("evil.wav").exists());
    const auto notZip = dir.getChildFile ("x.zip");
    notZip.replaceWithText ("hello");
    CHECK (io::unpackSounds (notZip, to, got).failed());
    dir.deleteRecursively();
}

TEST_CASE ("Only the battle's downloads are picked up", "[battle]")
{
    using io::Origin;
    CHECK (io::originFrom ("[ZoneTransfer]\r\nZoneId=3\r\nReferrerUrl=https://beat-battle.net/play/solo\r\nHostUrl=blob:https://beat-battle.net/123\r\n") == Origin::battleSite);
    CHECK (io::originFrom ("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=blob:https://beat-battle.net/123\r\n") == Origin::battleSite);
    CHECK (io::originFrom ("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://splice.com/a.wav\r\n") == Origin::elsewhere);
    CHECK (io::originFrom ("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://not-beat-battle.net/a.wav\r\n") == Origin::elsewhere);
    CHECK (io::originFrom ("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=about:internet\r\n") == Origin::unknown);
    CHECK (io::originFrom ({}) == Origin::notDownloaded);

    const auto dir = tempDir ("bb-downloads-test");
    const auto now = juce::Time::currentTimeMillis();
    dir.getChildFile ("beat_battle_trap_kit.zip").replaceWithText ("x");
    dir.getChildFile ("my beat.wav").replaceWithText ("x"); // your own export: not a download
    dir.getChildFile ("holiday.zip").replaceWithText ("x");
    dir.getChildFile ("beat_battle_trap_kit.zip.crdownload").replaceWithText ("x");
    const auto got = io::battleDownloads (dir, now);
    REQUIRE (got.size() == 1);
    CHECK (got[0].file.getFileName() == "beat_battle_trap_kit.zip");
    CHECK (io::battleDownloads (dir, now + 60000).empty()); // from before the battle
    dir.deleteRecursively();
}
