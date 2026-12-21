#include "plugins/PluginScan.h"

#include <iostream>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace bb::plugins
{
juce::StringArray defaultFolders()
{
    juce::StringArray f;
    f.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files").getChildFile ("VST3").getFullPathName());
    f.add (juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Common").getChildFile ("VST3").getFullPathName());
    return f;
}

juce::StringArray findPluginFiles (const juce::StringArray& folders)
{
    juce::VST3PluginFormat fmt;
    juce::FileSearchPath path;
    for (auto& f : folders)
        if (juce::File (f).isDirectory())
            path.add (juce::File (f));
    auto files = fmt.searchPathsForPlugins (path, true, false);
    files.sort (true);
    return files;
}

int runScanHelper (const juce::String& pluginFile)
{
#if JUCE_WINDOWS
    // no "has stopped working" box when a plug-in crashes: the helper just ends
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
    juce::VST3PluginFormat fmt;
    juce::OwnedArray<juce::PluginDescription> found;
    fmt.findAllTypesForFile (found, pluginFile);
    juce::XmlElement out ("SCAN");
    for (auto* d : found)
    {
        // load it as Beatbench will, prepare it and run a block: plug-ins that crash when used are caught here
        juce::String err;
        auto inst = fmt.createInstanceFromDescription (*d, 48000, 512, err);
        if (inst == nullptr)
        {
            auto* e = out.createNewChildElement ("FAILED");
            e->setAttribute ("name", d->name);
            e->setAttribute ("why", err.isNotEmpty() ? err : juce::String ("could not be loaded"));
            continue;
        }
        inst->enableAllBuses();
        inst->prepareToPlay (48000, 512);
        juce::AudioBuffer<float> b (std::max (2, std::max (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels())), 512);
        b.clear();
        juce::MidiBuffer midi;
        if (inst->acceptsMidi())
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 400);
        }
        inst->processBlock (b, midi);
        inst->releaseResources();
        d->isInstrument = d->isInstrument || (inst->acceptsMidi() && inst->getTotalNumInputChannels() == 0);
        out.addChildElement (d->createXml().release());
    }
    std::cout << out.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) << std::endl;
    return 0;
}

ScanResult scanInHelper (const juce::File& helperExe, const juce::String& pluginFile, int timeoutMs)
{
    ScanResult r;
    r.path = pluginFile;
    juce::ChildProcess cp;
    if (! cp.start (juce::StringArray { helperExe.getFullPathName(), pluginFile }, juce::ChildProcess::wantStdOut))
    {
        r.broken = true;
        r.why = "the scanner could not start";
        return r;
    }
    juce::String text;
    const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);
    char buf[4096];
    while (true)
    {
        const int n = cp.readProcessOutput (buf, sizeof (buf));
        if (n > 0)
            text += juce::String::fromUTF8 (buf, n);
        else if (! cp.isRunning())
            break;
        else
            juce::Thread::sleep (5);
        if (juce::Time::getMillisecondCounter() > until)
        {
            cp.kill();
            r.broken = true;
            r.why = "took too long to load";
            return r;
        }
    }
    const auto code = cp.getExitCode();
    const auto xml = juce::parseXML (text.fromFirstOccurrenceOf ("<SCAN", true, false));
    if (code != 0 || xml == nullptr)
    {
        r.broken = true;
        r.why = "crashed while loading";
        return r;
    }
    for (auto* e : xml->getChildIterator())
    {
        if (e->hasTagName ("FAILED"))
            continue;
        juce::PluginDescription d;
        if (d.loadFromXml (*e))
            r.found.push_back (d);
    }
    if (r.found.empty())
    {
        r.broken = true;
        const auto* f = xml->getChildByName ("FAILED");
        r.why = f != nullptr ? f->getStringAttribute ("why") : juce::String ("no plug-ins in it");
    }
    return r;
}

Catalog::Catalog (juce::File f) : file (std::move (f)) {}

void Catalog::load()
{
    const std::scoped_lock g (lock);
    known.clear();
    brokenFiles.clear();
    scannedAt.clear();
    const auto xml = juce::parseXML (file);
    if (xml == nullptr)
        return;
    if (auto* k = xml->getChildByName ("KNOWNPLUGINS"))
        known.recreateFromXml (*k);
    if (auto* b = xml->getChildByName ("BROKEN"))
        for (auto* e : b->getChildIterator())
            brokenFiles[e->getStringAttribute ("path")] = e->getStringAttribute ("why");
    if (auto* s = xml->getChildByName ("SCANNED"))
        for (auto* e : s->getChildIterator())
            scannedAt[e->getStringAttribute ("path")] = e->getStringAttribute ("time").getLargeIntValue();
}

void Catalog::save() const
{
    const std::scoped_lock g (lock);
    juce::XmlElement root ("BEATBENCHPLUGINS");
    if (auto k = known.createXml())
        root.addChildElement (k.release());
    auto* b = root.createNewChildElement ("BROKEN");
    for (auto& [p, why] : brokenFiles)
    {
        auto* e = b->createNewChildElement ("FILE");
        e->setAttribute ("path", p);
        e->setAttribute ("why", why);
    }
    auto* s = root.createNewChildElement ("SCANNED");
    for (auto& [p, t] : scannedAt)
    {
        auto* e = s->createNewChildElement ("FILE");
        e->setAttribute ("path", p);
        e->setAttribute ("time", juce::String (t));
    }
    file.getParentDirectory().createDirectory();
    root.writeTo (file);
}

std::vector<juce::PluginDescription> Catalog::instruments() const
{
    const std::scoped_lock g (lock);
    std::vector<juce::PluginDescription> out;
    for (auto& d : known.getTypes())
        if (d.isInstrument)
            out.push_back (d);
    return out;
}

std::vector<juce::PluginDescription> Catalog::effects() const
{
    const std::scoped_lock g (lock);
    std::vector<juce::PluginDescription> out;
    for (auto& d : known.getTypes())
        if (! d.isInstrument)
            out.push_back (d);
    return out;
}

std::optional<juce::PluginDescription> Catalog::find (const juce::String& id) const
{
    const std::scoped_lock g (lock);
    for (auto& d : known.getTypes())
        if (d.createIdentifierString() == id)
            return d;
    return std::nullopt;
}

int Catalog::rescan (const juce::File& helperExe, const juce::StringArray& folders, bool full, const std::function<void (int, int, const juce::String&)>& progress)
{
    const auto files = findPluginFiles (folders);
    {
        // files that are gone: forget them
        const std::scoped_lock g (lock);
        for (auto& d : known.getTypes())
            if (! files.contains (d.fileOrIdentifier))
                known.removeType (d);
        for (auto it = brokenFiles.begin(); it != brokenFiles.end();)
            it = files.contains (it->first) ? std::next (it) : brokenFiles.erase (it);
    }
    for (int i = 0; i < files.size(); ++i)
    {
        const auto& f = files[i];
        const auto t = juce::File (f).getLastModificationTime().toMilliseconds();
        bool skip = false;
        {
            const std::scoped_lock g (lock);
            skip = ! full && scannedAt.count (f) != 0 && scannedAt[f] == t;
        }
        if (progress)
            progress (i, files.size(), f);
        if (skip)
            continue;
        auto r = scanInHelper (helperExe, f);
        const std::scoped_lock g (lock);
        for (auto& d : known.getTypes())
            if (d.fileOrIdentifier == f)
                known.removeType (d);
        brokenFiles.erase (f);
        if (r.broken)
            brokenFiles[f] = r.why;
        for (auto& d : r.found)
            known.addType (d);
        scannedAt[f] = t;
    }
    if (progress)
        progress (files.size(), files.size(), {});
    save();
    const std::scoped_lock g (lock);
    return known.getNumTypes();
}
} // namespace bb::plugins
