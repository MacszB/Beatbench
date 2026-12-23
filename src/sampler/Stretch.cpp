#include "sampler/Stretch.h"

#include "model/JsValue.h"
#include "sampler/SamplerVoice.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <cmath>

namespace bb::sampler
{
StretchCache& StretchCache::shared()
{
    static StretchCache c;
    return c;
}

StretchCache::StretchCache() = default;
StretchCache::~StretchCache() { pool.removeAllJobs (true, 5000); }

juce::String StretchCache::keyOf (const juce::String& sid, bool rev, double k) { return sid + (rev ? "|1|" : "|0|") + juce::String (k, 4); }

std::vector<std::vector<float>> StretchCache::stretch (const std::vector<const std::vector<float>*>& chs, double k, double sr)
{
    const int n = chs.empty() ? 0 : static_cast<int> (chs[0]->size()), outN = std::max (1, static_cast<int> (std::lround (n * k)));
    const int nc = static_cast<int> (chs.size());
    std::vector<std::vector<float>> out (static_cast<size_t> (nc), std::vector<float> (static_cast<size_t> (outN), 0.0f));
    signalsmith::stretch::SignalsmithStretch<float> s (1); // a fixed seed: the same stretch every time
    s.presetDefault (nc, static_cast<float> (sr));
    std::vector<const float*> in;
    std::vector<float*> o;
    for (auto* c : chs)
        in.push_back (c->data());
    for (auto& c : out)
        o.push_back (c.data());
    if (! s.exact (in.data(), n, o.data(), outN))
    {
        // too short for the stretcher: the sound resampled to the length instead
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < outN; ++i)
            {
                const double x = i / k;
                const auto a = static_cast<size_t> (x);
                const double f = x - static_cast<double> (a);
                const auto& src = *chs[static_cast<size_t> (c)];
                out[static_cast<size_t> (c)][static_cast<size_t> (i)] = a + 1 < src.size() ? static_cast<float> (src[a] * (1 - f) + src[a + 1] * f) : (a < src.size() ? src[a] : 0.0f);
            }
    }
    return out;
}

class StretchCache::Job final : public juce::ThreadPoolJob
{
public:
    Job (StretchCache& c, std::shared_ptr<const Sample> s, double kk, juce::String key, int a, int b, double t)
        : juce::ThreadPoolJob ("stretch"), cache (c), sample (std::move (s)), k (kk), id (std::move (key)), from (a), to (b), tempo (t > 0 ? t : kk) {}
    JobStatus runJob() override
    {
        std::vector<const std::vector<float>*> chs;
        std::vector<std::vector<float>> cut;
        const bool part = from >= 0;
        if (part)
            for (auto& c : sample->channels)
                cut.emplace_back (c->channels[0].begin() + from, c->channels[0].begin() + to);
        for (size_t i = 0; i < sample->channels.size(); ++i)
            chs.push_back (part ? &cut[i] : &sample->channels[i]->channels[0]);
        auto out = stretch (chs, k, sample->sampleRate);
        auto r = std::make_shared<Result>();
        r->k = k;
        r->tempo = tempo;
        for (auto& c : out)
        {
            auto d = std::make_shared<dsp::AudioData>();
            d->sampleRate = sample->sampleRate;
            d->channels.push_back (std::move (c));
            r->channels.push_back (std::move (d));
        }
        r->seconds = r->channels[0]->length() / sample->sampleRate;
        std::lock_guard<std::mutex> g (cache.lock);
        auto& made = part ? cache.parts : cache.ready;
        auto& oldest = part ? cache.partOrder : cache.order;
        made[id] = r;
        oldest.push_back (id);
        cache.pending.erase (id);
        while (oldest.size() > (part ? 512u : 8u))
        {
            made.erase (oldest.front());
            oldest.erase (oldest.begin());
        }
        return jobHasFinished;
    }
    StretchCache& cache;
    std::shared_ptr<const Sample> sample;
    double k;
    juce::String id;
    int from, to; // the part of the sample (-1: all of it)
    double tempo;
};

std::shared_ptr<const StretchCache::Result> StretchCache::get (const Sample& s, bool rev, double k, double tempo)
{
    return find (ready, keyOf (s.sid, rev, k), s, rev, k, -1, -1, tempo);
}

std::shared_ptr<const StretchCache::Result> StretchCache::getPart (const Sample& s, bool rev, double k, int from, int to)
{
    from = std::clamp (from, 0, std::max (0, s.length - 1));
    to = std::clamp (to, from + 1, std::max (from + 1, s.length));
    return find (parts, keyOf (s.sid, rev, k) + "|" + juce::String (from) + "-" + juce::String (to), s, rev, k, from, to);
}

std::shared_ptr<const StretchCache::Result> StretchCache::find (std::map<juce::String, std::shared_ptr<const Result>>& made, const juce::String& key, const Sample& s, bool rev, double k, int from, int to, double tempo)
{
    std::lock_guard<std::mutex> g (lock);
    if (auto it = made.find (key); it != made.end())
        return it->second;
    if (pending.insert (key).second)
    {
        // the store keeps the sample alive; the job keeps its own reference
        auto keep = SampleStore::shared().find (s.sid, rev);
        if (keep == nullptr || keep.get() != &s)
            keep = std::make_shared<Sample> (s);
        pool.addJob (new Job (*this, keep, std::stod (juce::String (k, 4).toStdString()), key, from, to, tempo), true);
    }
    return nullptr;
}

std::shared_ptr<const StretchCache::Result> StretchCache::nearest (const juce::String& sid, bool rev, double k)
{
    const auto pre = sid + (rev ? "|1|" : "|0|");
    std::lock_guard<std::mutex> g (lock);
    std::shared_ptr<const Result> best;
    for (auto& [key, r] : ready)
        if (key.startsWith (pre) && (best == nullptr || std::abs (r->k - k) < std::abs (best->k - k)))
            best = r;
    return best;
}

bool StretchCache::busy (const juce::String& sid)
{
    std::lock_guard<std::mutex> g (lock);
    for (auto& p : pending)
        if (p.startsWith (sid + "|"))
            return true;
    return false;
}

void StretchCache::waitForAll (int ms)
{
    const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (ms);
    for (;;)
    {
        {
            std::lock_guard<std::mutex> g (lock);
            if (pending.empty())
                return;
        }
        if (juce::Time::getMillisecondCounter() > until)
            return;
        juce::Thread::sleep (20);
    }
}

void prepareStretches (const juce::var& S, bool wait)
{
    const double bpm = js::toNumber (S, "bpm");
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "sampler")
                smpPlay (c, bpm > 0 ? bpm : 120); // asks for the stretch it needs
    if (wait)
        StretchCache::shared().waitForAll();
}
} // namespace bb::sampler
