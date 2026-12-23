#include "engine/Instruments.h"

#include "model/JsValue.h"
#include "model/SoundCatalog.h"
#include "platform/Resource.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace bb::engine
{
namespace
{
constexpr size_t room = 160u * 1024u * 1024u; // decoded recordings kept that the project doesn't use

std::shared_ptr<const dsp::AudioData> decode (const juce::MemoryBlock& ogg)
{
    juce::OggVorbisAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> r (format.createReaderFor (new juce::MemoryInputStream (ogg, false), true));
    if (r == nullptr || r->lengthInSamples <= 0 || r->lengthInSamples > 60 * 48000)
        return nullptr;
    const int n = static_cast<int> (r->lengthInSamples);
    auto data = std::make_shared<dsp::AudioData>();
    data->sampleRate = r->sampleRate;
    data->channels.resize (1);
    data->channels[0].resize (static_cast<size_t> (n));
    float* out[] = { data->channels[0].data() };
    if (! r->read (out, 1, 0, n))
        return nullptr;
    return data;
}
} // namespace

Instruments& Instruments::shared()
{
    static Instruments i;
    return i;
}

Instruments::Instruments()
{
    const auto pack = platform::embedded ("BB_INSTRUMENTS");
    if (pack.data != nullptr)
        zip = std::make_unique<juce::ZipFile> (std::make_unique<juce::MemoryInputStream> (pack.data, pack.size, false));
}

std::shared_ptr<const dsp::AudioData> Instruments::find (const juce::String& file)
{
    {
        const juce::ScopedLock g (lock);
        if (auto it = held.find (file); it != held.end())
        {
            it->second.used = juce::Time::getMillisecondCounter();
            return it->second.data;
        }
    }
    juce::MemoryBlock ogg;
    {
        const juce::ScopedLock g (zipLock);
        const int i = zip != nullptr ? zip->getIndexOfFileName (file) : -1;
        if (i < 0)
            return nullptr;
        if (const std::unique_ptr<juce::InputStream> in (zip->createStreamForEntry (i)); in != nullptr)
            in->readIntoMemoryBlock (ogg);
    }
    auto data = decode (ogg); // (two threads may both decode it: the first one in is kept)
    if (data == nullptr)
        return nullptr;
    const juce::ScopedLock g (lock);
    auto& h = held[file];
    if (h.data == nullptr)
        h.data = std::move (data);
    h.used = juce::Time::getMillisecondCounter();
    auto result = h.data;
    trim();
    return result;
}

void Instruments::trim()
{
    size_t extra = 0;
    for (auto& [f, h] : held)
        if (wanted.count (f) == 0)
            extra += static_cast<size_t> (h.data->length()) * sizeof (float);
    while (extra > room)
    {
        auto oldest = held.end();
        for (auto it = held.begin(); it != held.end(); ++it)
            if (wanted.count (it->first) == 0 && (oldest == held.end() || it->second.used < oldest->second.used))
                oldest = it;
        if (oldest == held.end())
            break;
        extra -= static_cast<size_t> (oldest->second.data->length()) * sizeof (float);
        held.erase (oldest); // (a voice still playing it keeps its own hold)
    }
}

void Instruments::prepare (const juce::var& project)
{
    std::set<juce::String> now;
    if (auto* chans = js::get (project, "channels").getArray())
        for (auto& c : *chans)
            if (const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString()); s != nullptr && s->organic())
                if (auto* zones = js::get (s->params, "z").getArray())
                    for (auto& z : *zones)
                        now.insert (z[3].toString());
    std::vector<juce::String> need;
    {
        const juce::ScopedLock g (lock);
        if (now == wanted)
            return;
        for (auto& f : now)
            if (held.count (f) == 0)
                need.push_back (f);
        wanted = std::move (now);
        trim();
    }
    const int mine = ++generation;
    if (need.empty())
        return;
    if (pool == nullptr)
        pool = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Instruments").withNumberOfThreads (2).withDesiredThreadPriority (juce::Thread::Priority::low));
    for (auto& f : need)
        pool->addJob ([this, f, mine]
        {
            // a change since then dropped it: leave it
            if (mine != generation.load())
            {
                const juce::ScopedLock g (lock);
                if (wanted.count (f) == 0)
                    return;
            }
            find (f);
        });
}

void Instruments::finish()
{
    while (pool != nullptr && pool->getNumJobs() > 0)
        juce::Thread::sleep (2);
}

void Instruments::close()
{
    if (pool != nullptr)
        pool->removeAllJobs (true, 10000); // (a recording takes milliseconds)
    pool.reset();
}

int Instruments::count() { return zip != nullptr ? zip->getNumEntries() : 0; }

size_t Instruments::bytesHeld()
{
    const juce::ScopedLock g (lock);
    size_t n = 0;
    for (auto& [f, h] : held)
        n += static_cast<size_t> (h.data->length()) * sizeof (float);
    return n;
}
} // namespace bb::engine
