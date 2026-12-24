#include "io/PluginInstall.h"

#include <map>

namespace bb::io
{
namespace
{
// "a/b/Name.vst3/Contents/..." -> "a/b/Name.vst3"; empty when the entry isn't (in) a plug-in, or its path is unsafe
juce::String pluginRoot (const juce::String& entry)
{
    const auto path = entry.replaceCharacter ('\\', '/');
    if (path.startsWith ("/") || path.containsAnyOf (":*?\"<>|"))
        return {};
    juce::String root;
    const auto parts = juce::StringArray::fromTokens (path, "/", "");
    for (auto& p : parts)
    {
        if (p == "__MACOSX" || p == ".." || p == ".")
            return {};
        if (root.endsWithIgnoreCase (".vst3"))
            continue; // (the rest was only checked)
        root << (root.isEmpty() ? "" : "/") << p;
    }
    return root.endsWithIgnoreCase (".vst3") ? root : juce::String();
}

bool is64BitWindows (juce::InputStream& in)
{
    // the DOS header's magic, then the PE header it points at: machine 0x8664
    juce::MemoryBlock b;
    in.readIntoMemoryBlock (b, 4096);
    const auto* d = static_cast<const juce::uint8*> (b.getData());
    if (b.getSize() < 0x40 || d[0] != 'M' || d[1] != 'Z')
        return false;
    const auto pe = juce::ByteOrder::littleEndianInt (d + 0x3c);
    return pe + 6 <= b.getSize() && d[pe] == 'P' && d[pe + 1] == 'E' && juce::ByteOrder::littleEndianShort (d + pe + 4) == 0x8664;
}
} // namespace

juce::File pluginInstallFolder()
{
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Common").getChildFile ("VST3").getChildFile ("Beatbench");
}

juce::Result unpackPlugins (const juce::File& zipFile, const juce::File& folder, juce::Array<juce::File>& installed)
{
    juce::ZipFile zip (zipFile);
    std::map<juce::String, std::vector<int>> roots; // the plug-in's path in the zip -> its files
    juce::int64 total = 0;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* e = zip.getEntry (i);
        if (e->isSymbolicLink || e->filename.endsWithChar ('/') || e->filename.endsWithChar ('\\'))
            continue;
        if (const auto r = pluginRoot (e->filename); r.isNotEmpty())
        {
            roots[r].push_back (i);
            total += e->uncompressedSize;
        }
    }
    if (total > (juce::int64 (1) << 30))
        return juce::Result::fail ("That plug-in is too big to install from here.");
    for (auto& [root, files] : roots)
    {
        // a Windows one: a single file, or a folder with Contents/x86_64-win/<name>.vst3
        const bool single = files.size() == 1 && zip.getEntry (files[0])->filename.replaceCharacter ('\\', '/') == root;
        int binary = single ? files[0] : -1;
        for (int i : files)
            if (! single && zip.getEntry (i)->filename.replaceCharacter ('\\', '/').startsWithIgnoreCase (root + "/Contents/x86_64-win/") && zip.getEntry (i)->filename.endsWithIgnoreCase (".vst3"))
                binary = i;
        if (binary < 0)
            continue;
        if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (binary)); in == nullptr || ! is64BitWindows (*in))
            continue;
        const auto name = root.fromLastOccurrenceOf ("/", false, false);
        const auto target = folder.getChildFile (name), fresh = folder.getChildFile (name + ".new");
        if (const auto r = folder.createDirectory(); r.failed())
            return r;
        fresh.deleteRecursively();
        for (int i : files)
        {
            const auto rel = zip.getEntry (i)->filename.replaceCharacter ('\\', '/').substring (root.length()).trimCharactersAtStart ("/");
            const auto f = rel.isEmpty() ? fresh : fresh.getChildFile (rel);
            if (f != fresh && ! f.isAChildOf (fresh))
                return juce::Result::fail ("That zip isn't safe to unpack.");
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            f.getParentDirectory().createDirectory();
            juce::FileOutputStream out (f);
            if (in == nullptr || ! out.openedOk() || out.writeFromInputStream (*in, -1) != zip.getEntry (i)->uncompressedSize)
            {
                fresh.deleteRecursively();
                return juce::Result::fail ("Couldn't write " + name + " to " + folder.getFullPathName());
            }
        }
        if (target.exists() && ! target.deleteRecursively())
        {
            fresh.deleteRecursively();
            return juce::Result::fail (target.getFileNameWithoutExtension() + " is in use. Close the programs that use it, then try again.");
        }
        if (! fresh.moveFileTo (target))
            return juce::Result::fail ("Couldn't write " + name + " to " + folder.getFullPathName());
        installed.add (target);
    }
    return installed.isEmpty() ? juce::Result::fail ("There is no Windows plug-in in that file.") : juce::Result::ok();
}

juce::Result installPlugin (const FileOffer& offer, const juce::File& folder, const std::atomic<bool>& stop, const std::function<void (double, bool)>& progress, juce::Array<juce::File>& installed)
{
    const juce::TemporaryFile temp (".zip");
    if (const auto r = download (offer, temp.getFile(), stop, progress); r.failed())
    {
        temp.getFile().getSiblingFile (temp.getFile().getFileName() + ".part").deleteFile();
        return r;
    }
    return unpackPlugins (temp.getFile(), folder, installed);
}
} // namespace bb::io
