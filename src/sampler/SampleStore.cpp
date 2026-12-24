#include "sampler/SampleStore.h"

#include "platform/SaveLater.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

namespace bb::sampler
{
SampleStore& SampleStore::shared()
{
    static SampleStore s;
    return s;
}

void SampleStore::setFolder (juce::File folder)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    dir = std::move (folder);
    memory.clear();
    reversedMemory.clear();
    missing.clear();
    names = new juce::DynamicObject();
    platform::finishSaves();
    if (auto o = juce::JSON::parse (dir.getChildFile ("index.json")); auto* obj = o.getDynamicObject())
        names = obj;
}

juce::File SampleStore::folder() const
{
    std::lock_guard<std::recursive_mutex> g (lock);
    return dir;
}

std::vector<int16_t> SampleStore::toInt16 (const std::vector<float>& x)
{
    // samples.js toI: clamp, then x32768 below zero and x32767 above, rounded as Math.round
    std::vector<int16_t> a (x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double v = std::clamp (static_cast<double> (x[i]), -1.0, 1.0);
        a[i] = static_cast<int16_t> (std::floor ((v < 0 ? v * 32768 : v * 32767) + .5));
    }
    return a;
}

juce::String SampleStore::hashPCM (const std::vector<std::vector<int16_t>>& chs, int sr)
{
    // the web app's hash, with JavaScript's 32-bit integer rules (Math.imul, >>>, <<)
    uint32_t h1 = 2166136261u ^ static_cast<uint32_t> (sr);
    uint32_t h2 = 0x9e3779b9u ^ static_cast<uint32_t> (chs.empty() ? 0 : chs[0].size());
    for (const auto& c : chs)
        for (size_t i = 0; i < c.size(); ++i)
        {
            const int32_t v = c[i];
            h1 = (h1 ^ static_cast<uint32_t> (v)) * 16777619u;
            h2 = (h2 ^ static_cast<uint32_t> (v + static_cast<int32_t> (i))) * 2246822519u;
            h2 = (h2 << 13) | (h2 >> 19);
        }
    const auto base36 = [] (uint32_t x)
    {
        juce::String s;
        do
        {
            s = juce::String::charToString ("0123456789abcdefghijklmnopqrstuvwxyz"[x % 36]) + s;
            x /= 36;
        } while (x != 0);
        return s;
    };
    return "sm" + base36 (h1) + base36 (h2);
}

std::shared_ptr<Sample> SampleStore::make (const juce::String& sid, const juce::String& name, double sr, const std::vector<std::vector<int16_t>>& ints) const
{
    auto s = std::make_shared<Sample>();
    s->sid = sid;
    s->name = name;
    s->sampleRate = sr;
    s->length = std::max<int> (1, ints.empty() ? 1 : static_cast<int> (ints[0].size()));
    for (const auto& c : ints)
    {
        auto d = std::make_shared<dsp::AudioData>();
        d->sampleRate = sr;
        d->channels.assign (1, std::vector<float> (static_cast<size_t> (s->length), 0.0f));
        auto& out = d->channels[0];
        for (size_t i = 0; i < c.size(); ++i)
        {
            out[i] = c[i] / 32768.0f;
            s->peak = std::max (s->peak, std::abs (out[i]));
        }
        const int nb = (s->length + Sample::block - 1) / Sample::block;
        std::vector<float> mn (static_cast<size_t> (nb), 1.0f), mx (static_cast<size_t> (nb), -1.0f);
        for (int i = 0; i < s->length; ++i)
        {
            const auto b = static_cast<size_t> (i / Sample::block);
            mn[b] = std::min (mn[b], out[static_cast<size_t> (i)]);
            mx[b] = std::max (mx[b], out[static_cast<size_t> (i)]);
        }
        s->blockMin.push_back (std::move (mn));
        s->blockMax.push_back (std::move (mx));
        s->channels.push_back (std::move (d));
    }
    return s;
}

bool SampleStore::write (const juce::String& sid, const juce::String& name, double sr, const std::vector<std::vector<int16_t>>& ints)
{
    if (dir == juce::File() || ! dir.createDirectory())
        return false;
    const auto f = dir.getChildFile (sid + ".wav");
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
    if (out == nullptr)
        return false;
    juce::WavAudioFormat wav;
    const auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (static_cast<int> (ints.size())).withBitsPerSample (16);
    auto writer = wav.createWriterFor (out, opts);
    if (writer == nullptr)
        return false;
    // exactly the 16-bit values: AudioFormatWriter takes left-justified 32-bit integers
    const int n = static_cast<int> (ints[0].size());
    std::vector<std::vector<int>> wide (ints.size(), std::vector<int> (static_cast<size_t> (n)));
    std::vector<const int*> ptrs;
    for (size_t c = 0; c < ints.size(); ++c)
    {
        for (int i = 0; i < n; ++i)
            wide[c][static_cast<size_t> (i)] = static_cast<int> (ints[c][static_cast<size_t> (i)]) * 65536;
        ptrs.push_back (wide[c].data());
    }
    ptrs.push_back (nullptr);
    if (! writer->write (ptrs.data(), n))
        return false;
    writer.reset();
    names->setProperty (sid, name);
    saveIndex();
    return true;
}

void SampleStore::saveIndex()
{
    if (dir != juce::File())
        platform::saveLater (dir.getChildFile ("index.json"), juce::JSON::toString (juce::var (names.get())));
}

juce::String SampleStore::store (std::vector<std::vector<float>> chs, double sr, const juce::String& rawName)
{
    if (chs.size() > 2)
        chs.resize (2);
    if (chs.size() == 2)
    {
        bool same = true;
        for (size_t i = 0; i < chs[0].size() && i < chs[1].size(); i += 3)
            if (std::abs (chs[0][i] - chs[1][i]) > 2e-4f)
            {
                same = false;
                break;
            }
        if (same)
            chs.resize (1);
    }
    std::vector<std::vector<int16_t>> ints;
    for (auto& c : chs)
        ints.push_back (toInt16 (c));
    const int rate = juce::roundToInt (sr);
    const auto sid = hashPCM (ints, rate);
    const auto name = (rawName.isEmpty() ? juce::String ("Sample") : rawName).substring (0, 60);
    std::lock_guard<std::recursive_mutex> g (lock);
    if (memory.count (sid) == 0)
        memory[sid] = make (sid, name, rate, ints);
    missing.erase (sid);
    if (! dir.getChildFile (sid + ".wav").existsAsFile())
        write (sid, name, rate, ints);
    return sid;
}

std::shared_ptr<const Sample> SampleStore::load (const juce::String& sid)
{
    const auto f = dir.getChildFile (sid + ".wav");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? wav.createReaderFor (f.createInputStream().release(), true) : nullptr);
    if (r == nullptr || r->numChannels < 1)
        return nullptr;
    const int n = static_cast<int> (r->lengthInSamples), chans = static_cast<int> (std::min (2u, r->numChannels));
    std::vector<std::vector<int>> wide (static_cast<size_t> (chans), std::vector<int> (static_cast<size_t> (n)));
    std::vector<int*> ptrs;
    for (auto& w : wide)
        ptrs.push_back (w.data());
    if (! r->read (ptrs.data(), chans, 0, n, false))
        return nullptr;
    std::vector<std::vector<int16_t>> ints (static_cast<size_t> (chans), std::vector<int16_t> (static_cast<size_t> (n)));
    for (size_t c = 0; c < ints.size(); ++c)
        for (size_t i = 0; i < static_cast<size_t> (n); ++i)
            ints[c][i] = static_cast<int16_t> (wide[c][i] >> 16);
    const auto name = names->getProperty (sid).toString();
    return make (sid, name.isEmpty() ? juce::String ("Sample") : name, r->sampleRate, ints);
}

std::shared_ptr<const Sample> SampleStore::find (const juce::String& sid, bool reversed)
{
    if (sid.isEmpty())
        return nullptr;
    std::lock_guard<std::recursive_mutex> g (lock);
    if (reversed)
    {
        if (auto it = reversedMemory.find (sid); it != reversedMemory.end())
            return it->second;
        auto fwd = find (sid, false);
        if (fwd == nullptr)
            return nullptr;
        // samples.js view(e, true): the sample backwards, made once and kept
        std::vector<std::vector<int16_t>> ints;
        for (auto& c : fwd->channels)
        {
            std::vector<int16_t> x (c->channels[0].size());
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = static_cast<int16_t> (std::lround (c->channels[0][x.size() - 1 - i] * 32768.0f));
            ints.push_back (std::move (x));
        }
        auto rev = make (sid, fwd->name, fwd->sampleRate, ints);
        reversedMemory[sid] = rev;
        return rev;
    }
    if (auto it = memory.find (sid); it != memory.end())
        return it->second;
    if (missing.count (sid) != 0)
        return nullptr;
    auto s = load (sid);
    if (s == nullptr)
    {
        missing[sid] = true;
        return nullptr;
    }
    memory[sid] = s;
    return s;
}

bool SampleStore::has (const juce::String& sid) { return find (sid) != nullptr; }

juce::StringArray SampleStore::ids() const
{
    std::lock_guard<std::recursive_mutex> g (lock);
    juce::StringArray out;
    for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "sm*.wav"))
        out.add (f.getFileNameWithoutExtension());
    for (const auto& [sid, s] : memory)
        out.addIfNotAlreadyThere (sid);
    return out;
}

juce::var SampleStore::pack (const juce::StringArray& sids)
{
    juce::Array<juce::var> out;
    juce::StringArray seen;
    for (const auto& sid : sids)
    {
        if (seen.contains (sid))
            continue;
        seen.add (sid);
        auto s = find (sid);
        if (s == nullptr)
            continue;
        juce::Array<juce::var> chs;
        for (auto& c : s->channels)
        {
            juce::MemoryBlock mb (c->channels[0].size() * 2);
            auto* p = static_cast<uint8_t*> (mb.getData());
            for (size_t i = 0; i < c->channels[0].size(); ++i)
            {
                const auto v = static_cast<uint16_t> (static_cast<int16_t> (std::lround (c->channels[0][i] * 32768.0f)));
                p[2 * i] = static_cast<uint8_t> (v & 0xff);
                p[2 * i + 1] = static_cast<uint8_t> (v >> 8);
            }
            chs.add (juce::Base64::toBase64 (mb.getData(), mb.getSize())); // standard base64, as btoa
        }
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", sid);
        o->setProperty ("name", s->name);
        o->setProperty ("sr", s->sampleRate);
        o->setProperty ("ch", chs);
        out.add (juce::var (o));
    }
    return out;
}

int SampleStore::unpack (const juce::var& list)
{
    int n = 0;
    if (auto* a = list.getArray())
        for (auto& s : *a)
        {
            const auto sid = s.getProperty ("id", {}).toString();
            const auto* ch = s.getProperty ("ch", {}).getArray();
            if (sid.isEmpty() || ch == nullptr || ch->isEmpty())
                continue;
            std::vector<std::vector<int16_t>> ints;
            for (int c = 0; c < std::min (2, ch->size()); ++c)
            {
                juce::MemoryOutputStream bytes;
                if (! juce::Base64::convertFromBase64 (bytes, ch->getReference (c).toString()))
                    break;
                const auto* p = static_cast<const uint8_t*> (bytes.getData());
                std::vector<int16_t> x (bytes.getDataSize() / 2);
                for (size_t i = 0; i < x.size(); ++i)
                    x[i] = static_cast<int16_t> (static_cast<uint16_t> (p[2 * i] | (p[2 * i + 1] << 8)));
                ints.push_back (std::move (x));
            }
            if (ints.empty() || ints[0].empty())
                continue;
            const double sr = s.getProperty ("sr", 44100);
            const auto name = s.getProperty ("name", "Sample").toString().substring (0, 60);
            std::lock_guard<std::recursive_mutex> g (lock);
            memory[sid] = make (sid, name, sr > 0 ? sr : 44100, ints);
            reversedMemory.erase (sid);
            missing.erase (sid);
            write (sid, name, sr > 0 ? sr : 44100, ints);
            ++n;
        }
    return n;
}

juce::File SampleStore::fileFor (const juce::String& sid) const
{
    std::lock_guard<std::recursive_mutex> g (lock);
    return dir.getChildFile (sid + ".wav");
}

juce::String SampleStore::nameOf (const juce::String& sid) const
{
    std::lock_guard<std::recursive_mutex> g (lock);
    if (auto it = memory.find (sid); it != memory.end())
        return it->second->name;
    return names->getProperty (sid).toString();
}

bool SampleStore::addWav (const juce::String& sid, const juce::String& name, const juce::MemoryBlock& wav)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    const auto f = dir.getChildFile (sid + ".wav");
    if (f.existsAsFile())
        return false;
    if (! dir.createDirectory() || ! f.replaceWithData (wav.getData(), wav.getSize()))
        return false;
    names->setProperty (sid, name.isEmpty() ? juce::String ("Sample") : name);
    saveIndex();
    missing.erase (sid);
    return true;
}

void SampleStore::remove (const juce::String& sid)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    memory.erase (sid);
    reversedMemory.erase (sid);
    dir.getChildFile (sid + ".wav").deleteFile();
    names->removeProperty (sid);
    saveIndex();
}
} // namespace bb::sampler
