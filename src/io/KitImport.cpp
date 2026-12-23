#include "io/KitImport.h"

#include "io/AudioImport.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace bb::io
{
bool isZip (const juce::File& f) { return f.hasFileExtension ("zip"); }

bool isBattleKit (const juce::File& f) { return isZip (f) && f.getFileName().startsWithIgnoreCase ("beat_battle"); }

juce::String kitNameFor (const juce::File& zip)
{
    auto n = soundNameFor (zip);
    if (isBattleKit (zip))
    {
        n = n.substring (juce::String ("beat battle").length()).trim();
        if (const int k = n.indexOfWholeWordIgnoreCase ("kit"); k >= 0)
            n = n.substring (0, k + 3); // (without the browser's " (1)")
    }
    n = n.substring (0, 1).toUpperCase() + n.substring (1);
    return n.isEmpty() ? juce::String ("Kit") : n.substring (0, 40);
}

juce::Result unpackSounds (const juce::File& file, const juce::File& folder, std::vector<juce::File>& out)
{
    constexpr int most = 200;
    constexpr juce::int64 mostBytes = 600ll * 1024 * 1024;
    out.clear();
    juce::ZipFile zip (file);
    if (zip.getNumEntries() == 0)
        return juce::Result::fail (file.getFileName() + " is empty or isn't a ZIP file");
    if (! folder.createDirectory())
        return juce::Result::fail ("Could not make a temporary folder");
    juce::int64 total = 0;
    zip.sortEntriesByFilename();
    for (int i = 0; i < zip.getNumEntries() && static_cast<int> (out.size()) < most; ++i)
    {
        const auto* e = zip.getEntry (i);
        if (e == nullptr || e->isSymbolicLink || e->filename.startsWith ("__MACOSX"))
            continue;
        const auto name = juce::File::createLegalFileName (e->filename.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        if (name.isEmpty() || name.startsWithChar ('.') || ! isAudioFile (folder.getChildFile (name)))
            continue;
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        const auto to = folder.getNonexistentChildFile (name.upToLastOccurrenceOf (".", false, false), name.fromLastOccurrenceOf (".", true, false), false);
        juce::FileOutputStream os (to);
        if (in == nullptr || ! os.openedOk())
            continue;
        char block[32768];
        for (juce::ssize_t n = 0; (n = in->read (block, sizeof (block))) > 0;)
        {
            if ((total += n) > mostBytes)
                return juce::Result::fail (file.getFileName() + " unpacks to more than 600 MB");
            if (! os.write (block, static_cast<size_t> (n)))
                return juce::Result::fail ("The disk is full");
        }
        out.push_back (to);
    }
    return out.empty() ? juce::Result::fail (file.getFileName() + " has no sounds in it") : juce::Result::ok();
}

Origin originFrom (const juce::String& zone)
{
    if (! zone.containsIgnoreCase ("ZoneId"))
        return Origin::notDownloaded;
    bool other = false;
    for (auto& line : juce::StringArray::fromLines (zone))
        for (auto* k : { "HostUrl=", "ReferrerUrl=" })
            if (line.startsWithIgnoreCase (k))
            {
                auto u = line.substring (juce::String (k).length()).trim();
                if (u.startsWithIgnoreCase ("blob:"))
                    u = u.substring (5);
                if (! u.startsWithIgnoreCase ("http"))
                    continue; // (about:internet: a private window says no more)
                const auto host = juce::URL (u).getDomain().toLowerCase();
                if (host == "beat-battle.net" || host.endsWith (".beat-battle.net"))
                    return Origin::battleSite;
                other = other || host.isNotEmpty();
            }
    return other ? Origin::elsewhere : Origin::unknown;
}

Origin originOf (const juce::File& f)
{
    std::ifstream in (std::filesystem::path ((f.getFullPathName() + ":Zone.Identifier").toWideCharPointer()), std::ios::binary);
    if (! in)
        return Origin::notDownloaded;
    std::string text { std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>() };
    text.resize (std::min<size_t> (text.size(), 8192));
    return originFrom (juce::String::fromUTF8 (text.c_str()));
}

std::vector<Arrival> battleDownloads (const juce::File& dir, juce::int64 since)
{
    std::vector<Arrival> out;
    if (! dir.isDirectory())
        return out;
    const juce::Time from (since - 2000);
    for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFiles))
    {
        if (e.getModificationTime() < from && e.getCreationTime() < from)
            continue;
        const auto f = e.getFile();
        const bool kit = isBattleKit (f);
        if ((! isZip (f) && ! isAudioFile (f)) || e.getFileSize() == 0)
            continue;
        const auto o = originOf (f);
        if (o == Origin::battleSite || kit || (o == Origin::unknown && isAudioFile (f)))
            out.push_back ({ f, f.getFileName() + "|" + juce::String (e.getFileSize()) + "|" + juce::String (e.getModificationTime().toMilliseconds()) });
    }
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.file.getFileName().compareNatural (b.file.getFileName()) < 0; });
    return out;
}
} // namespace bb::io
