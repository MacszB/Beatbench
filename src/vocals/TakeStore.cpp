#include "vocals/TakeStore.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

namespace bb::vocals
{
namespace
{
bool writeFloatWav (const juce::File& f, const std::vector<float>& x, double sr)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
    if (out == nullptr)
        return false;
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (1).withBitsPerSample (32));
    if (w == nullptr)
        return false;
    const float* ch[] = { x.data() };
    return w->writeFromFloatArrays (ch, 1, static_cast<int> (x.size()));
}
bool readWav (const juce::File& f, std::vector<float>& x, double& sr)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? wav.createReaderFor (f.createInputStream().release(), true) : nullptr);
    if (r == nullptr)
        return false;
    juce::AudioBuffer<float> b (1, static_cast<int> (r->lengthInSamples));
    r->read (&b, 0, b.getNumSamples(), 0, true, false);
    x.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    sr = r->sampleRate;
    return true;
}
} // namespace

TakeStore& TakeStore::shared()
{
    static TakeStore s;
    return s;
}

void TakeStore::setFolder (juce::File folder)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    dir = std::move (folder);
    memory.clear();
}

juce::File TakeStore::fileFor (const juce::String& id, bool pre) const
{
    std::lock_guard<std::recursive_mutex> g (lock);
    return dir.getChildFile (id + (pre ? ".pre.wav" : ".wav"));
}

bool TakeStore::put (const juce::String& id, std::vector<float> raw, double sr, std::vector<float> pre, std::vector<float> right)
{
    auto t = std::make_shared<TakeAudio>();
    t->raw = std::move (raw);
    t->pre = std::move (pre);
    t->right = std::move (right);
    t->sampleRate = sr;
    std::lock_guard<std::recursive_mutex> g (lock);
    memory[id] = t;
    if (dir == juce::File() || ! dir.createDirectory())
        return false;
    bool ok = writeFloatWav (fileFor (id), t->raw, sr);
    if (! t->pre.empty())
        ok = writeFloatWav (fileFor (id, true), t->pre, sr) && ok;
    if (! t->right.empty())
        ok = writeFloatWav (rightFileFor (id), t->right, sr) && ok;
    return ok;
}

juce::File TakeStore::rightFileFor (const juce::String& id) const { return dir.getChildFile (id + ".right.wav"); }

std::shared_ptr<const TakeAudio> TakeStore::find (const juce::String& id)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    if (auto it = memory.find (id); it != memory.end())
        return it->second;
    auto t = std::make_shared<TakeAudio>();
    double sr = 48000, sr2 = 48000;
    if (! readWav (fileFor (id), t->raw, sr))
        return nullptr;
    t->sampleRate = sr;
    readWav (fileFor (id, true), t->pre, sr2);
    if (rightFileFor (id).existsAsFile())
        readWav (rightFileFor (id), t->right, sr2);
    memory[id] = t;
    return t;
}

void TakeStore::remove (const juce::String& id)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    memory.erase (id);
    fileFor (id).deleteFile();
    fileFor (id, true).deleteFile();
    rightFileFor (id).deleteFile();
}

juce::String TakeStore::toBase64 (const std::vector<float>& f)
{
    // vocals.js b64: clamp, then x32768 below zero and x32767 above, cut to an integer (Int16Array)
    juce::MemoryBlock mb (f.size() * 2);
    auto* p = static_cast<uint8_t*> (mb.getData());
    for (size_t i = 0; i < f.size(); ++i)
    {
        const double v = std::clamp (static_cast<double> (f[i]), -1.0, 1.0);
        const auto s = static_cast<int16_t> (std::trunc (v < 0 ? v * 32768 : v * 32767));
        p[2 * i] = static_cast<uint8_t> (static_cast<uint16_t> (s) & 0xff);
        p[2 * i + 1] = static_cast<uint8_t> (static_cast<uint16_t> (s) >> 8);
    }
    return juce::Base64::toBase64 (mb.getData(), mb.getSize());
}

std::vector<float> TakeStore::fromBase64 (const juce::String& s)
{
    juce::MemoryOutputStream bytes;
    if (! juce::Base64::convertFromBase64 (bytes, s))
        return {};
    const auto* p = static_cast<const uint8_t*> (bytes.getData());
    std::vector<float> f (bytes.getDataSize() / 2);
    for (size_t i = 0; i < f.size(); ++i)
        f[i] = static_cast<int16_t> (static_cast<uint16_t> (p[2 * i] | (p[2 * i + 1] << 8))) / 32768.0f;
    return f;
}

juce::var TakeStore::pack (const juce::StringArray& ids)
{
    juce::Array<juce::var> out;
    for (auto& id : ids)
        if (auto t = find (id))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", id);
            o->setProperty ("sr", t->sampleRate);
            o->setProperty ("raw", toBase64 (t->raw));
            o->setProperty ("pre", t->pre.empty() ? juce::var() : juce::var (toBase64 (t->pre)));
            out.add (juce::var (o));
        }
    return out;
}

int TakeStore::unpack (const juce::var& list)
{
    int n = 0;
    if (auto* a = list.getArray())
        for (auto& t : *a)
        {
            const auto id = t.getProperty ("id", {}).toString();
            const auto raw = t.getProperty ("raw", {}).toString();
            if (id.isEmpty() || raw.isEmpty())
                continue;
            const double sr = t.getProperty ("sr", 44100);
            const auto pre = t.getProperty ("pre", {});
            put (id, fromBase64 (raw), sr > 0 ? sr : 44100, pre.isString() ? fromBase64 (pre.toString()) : std::vector<float>());
            ++n;
        }
    return n;
}
} // namespace bb::vocals
