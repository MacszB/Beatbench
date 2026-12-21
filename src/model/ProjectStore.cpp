#include "model/ProjectStore.h"

#include "model/JsValue.h"

namespace bb::model
{
juce::Result saveBbz (const juce::File& file, const juce::String& projectJson, const std::vector<std::pair<juce::String, juce::MemoryBlock>>& audio)
{
    juce::ZipFile::Builder zip;
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (projectJson.toRawUTF8(), projectJson.getNumBytesAsUTF8(), true), 9, "project.json", juce::Time::getCurrentTime());
    for (const auto& [path, bytes] : audio)
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (bytes, true), 0, path, juce::Time::getCurrentTime()); // audio is stored, not compressed
    const auto temp = file.getSiblingFile (file.getFileName() + ".saving");
    {
        juce::FileOutputStream out (temp);
        if (! out.openedOk())
            return juce::Result::fail ("Could not write " + file.getFullPathName());
        out.setPosition (0);
        out.truncate();
        if (! zip.writeToStream (out, nullptr))
            return juce::Result::fail ("Could not write " + file.getFullPathName());
        out.flush();
        if (out.getStatus().failed())
            return out.getStatus();
    }
    // replace the old file only once the new one is complete
    if (! temp.moveFileTo (file))
    {
        temp.deleteFile();
        return juce::Result::fail ("Could not replace " + file.getFullPathName());
    }
    return juce::Result::ok();
}

juce::Result loadProjectText (const juce::File& file, juce::String& json, std::vector<std::pair<juce::String, juce::MemoryBlock>>* audio)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
        return juce::Result::fail ("Could not read " + file.getFullPathName());
    if (data.getSize() >= 4 && data[0] == 'P' && data[1] == 'K')
    {
        juce::MemoryInputStream source (data, false);
        juce::ZipFile zip (source);
        const int i = zip.getIndexOfFileName ("project.json");
        if (i < 0)
            return juce::Result::fail (file.getFileName() + " is not a Beatbench project (no project.json inside)");
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        if (in == nullptr)
            return juce::Result::fail ("Could not read project.json in " + file.getFileName());
        json = in->readEntireStreamAsString();
        if (audio != nullptr)
            for (int k = 0; k < zip.getNumEntries(); ++k)
                if (const auto* e = zip.getEntry (k); e != nullptr && e->filename.startsWith ("audio/"))
                    if (std::unique_ptr<juce::InputStream> s (zip.createStreamForEntry (k)); s != nullptr)
                    {
                        juce::MemoryBlock mb;
                        s->readIntoMemoryBlock (mb);
                        audio->emplace_back (e->filename, std::move (mb));
                    }
        return juce::Result::ok();
    }
    json = data.toString();
    return juce::Result::ok();
}

std::vector<Backups::Entry> Backups::list() const
{
    // backup-<ms>-<patterns>p-<channels>c.json
    std::vector<Entry> out;
    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "backup-*.json"))
    {
        const auto parts = juce::StringArray::fromTokens (f.getFileNameWithoutExtension(), "-", "");
        if (parts.size() != 4)
            continue;
        out.push_back ({ juce::Time (parts[1].getLargeIntValue()), parts[2].getIntValue(), parts[3].getIntValue(), f });
    }
    std::sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b) { return a.time > b.time; });
    return out;
}

bool Backups::add (const juce::String& projectJson, int keep, bool manual)
{
    auto entries = list();
    if (! manual && ! entries.empty() && entries.front().file.loadFileAsString() == projectJson)
        return false;
    if (! dir.createDirectory())
        return false;
    const auto S = juce::JSON::parse (projectJson);
    auto now = juce::Time::currentTimeMillis();
    if (! entries.empty() && now <= entries.front().time.toMilliseconds())
        now = entries.front().time.toMilliseconds() + 1; // two in the same millisecond stay apart
    const auto f = dir.getChildFile ("backup-" + juce::String (now) + "-" + juce::String (js::get (S, "patterns").size()) + "p-"
                                     + juce::String (js::get (S, "channels").size()) + "c.json");
    if (! f.replaceWithText (projectJson))
        return false;
    entries = list();
    for (size_t i = static_cast<size_t> (std::max (1, keep)); i < entries.size(); ++i)
        entries[i].file.deleteFile();
    return true;
}
} // namespace bb::model
