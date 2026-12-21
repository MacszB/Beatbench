#include "vocals/VocalProcessor.h"

#include "model/VocalPresets.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <juce_events/juce_events.h>

namespace bb::vocals
{
namespace
{
double num (const juce::var& o, const char* k, double def)
{
    const auto v = js::get (o, k);
    return js::isNullish (v) ? def : js::toNumber (v);
}
const std::map<juce::String, std::vector<int>>& scales()
{
    static const std::map<juce::String, std::vector<int>> s { { "major", { 0, 2, 4, 5, 7, 9, 11 } }, { "minor", { 0, 2, 3, 5, 7, 8, 10 } },
                                                             { "dorian", { 0, 2, 3, 5, 7, 9, 10 } }, { "phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
                                                             { "mixolydian", { 0, 2, 4, 5, 7, 9, 10 } }, { "harmonic minor", { 0, 2, 3, 5, 7, 8, 11 } },
                                                             { "major pentatonic", { 0, 2, 4, 7, 9 } }, { "minor pentatonic", { 0, 3, 5, 7, 10 } } };
    return s;
}
} // namespace

std::array<bool, 12> maskOf (const juce::var& S, const juce::var& ch)
{
    const auto t = js::get (js::get (ch, "vox"), "tune");
    std::array<bool, 12> m {};
    const auto notes = js::get (t, "notes");
    if (js::get (t, "scale").toString() == "custom" && notes.isString() && notes.toString().length() == 12)
    {
        for (int i = 0; i < 12; ++i)
            m[static_cast<size_t> (i)] = notes.toString()[i] == '1';
        return m;
    }
    const auto keyV = js::get (t, "key");
    const int key = keyV.toString() == "auto" || js::isNullish (keyV) ? static_cast<int> (num (S, "key", 0)) : static_cast<int> (js::toNumber (keyV));
    const auto sc = js::get (t, "scale").toString() == "auto" || js::isNullish (js::get (t, "scale")) ? js::get (S, "scale").toString() : js::get (t, "scale").toString();
    const auto it = scales().find (sc);
    for (int pc = 0; pc < 12; ++pc)
        m[static_cast<size_t> (pc)] = it == scales().end() || std::find (it->second.begin(), it->second.end(), ((pc - key) % 12 + 12) % 12) != it->second.end();
    return m;
}

juce::String processKey (const juce::var& S, const juce::var& take)
{
    const auto ch = model::chan (S, js::get (take, "ch"));
    if (! js::truthy (ch) || js::get (ch, "type").toString() != "vocal")
        return {}; // an audio track's takes play as they were recorded
    const auto vox = js::get (ch, "vox");
    juce::String m;
    for (auto b : maskOf (S, ch))
        m << (b ? "1" : "0");
    return juce::JSON::toString (js::get (vox, "clean"), true) + "|" + juce::JSON::toString (js::get (vox, "tune"), true) + m + "|" + juce::JSON::toString (model::effectiveFx (vox), true)
         + "|" + juce::JSON::toString (js::get (vox, "harm"), true) + "|" + juce::JSON::toString (js::get (take, "edits"), true);
}

VocalProcessor& VocalProcessor::shared()
{
    static VocalProcessor p;
    return p;
}

VocalProcessor::VocalProcessor() : juce::Thread ("Vocal processing") {}
VocalProcessor::~VocalProcessor() { stopThread (4000); }

std::shared_ptr<const TakeAudio> VocalProcessor::audioFor (const juce::String& id)
{
    if (! bypass.load())
    {
        const std::scoped_lock g (lock);
        if (auto it = entries.find (id); it != entries.end() && it->second.proc != nullptr)
            return it->second.proc;
    }
    return TakeStore::shared().find (id);
}

std::optional<VocalProcessor::Info> VocalProcessor::info (const juce::String& id)
{
    const std::scoped_lock g (lock);
    auto it = entries.find (id);
    if (it == entries.end() || ! it->second.an)
        return std::nullopt;
    return Info { it->second.cleanInfo, it->second.curve, *it->second.an };
}

void VocalProcessor::update (const juce::var& S, const juce::String& first)
{
    std::vector<Job> jobs;
    if (auto* takes = js::get (S, "takes").getArray())
        for (auto& t : *takes)
        {
            const auto id = js::get (t, "id").toString();
            const auto key = processKey (S, t);
            if (key.isEmpty())
                continue;
            {
                const std::scoped_lock g (lock);
                if (wanted[id] == key)
                    continue;
                wanted[id] = key;
            }
            const auto ch = model::chan (S, js::get (t, "ch"));
            const auto vox = js::get (ch, "vox");
            const auto cl = js::get (vox, "clean"), tu = js::get (vox, "tune"), fx = model::effectiveFx (vox), h = js::get (vox, "harm");
            Job j;
            j.id = id;
            j.name = js::get (t, "name").toString();
            j.key = key;
            j.cleanOn = js::truthy (js::get (cl, "on"));
            j.cleanKey = j.cleanOn ? juce::JSON::toString (cl, true) : juce::String ("off");
            j.clean = { num (cl, "amt", .6), num (cl, "sens", .5), num (cl, "gate", .2), num (cl, "low", 75), js::get (cl, "hum").toString().isEmpty() ? juce::String ("auto") : js::get (cl, "hum").toString() };
            j.breath = num (cl, "breath", 0);
            j.tune = { js::truthy (js::get (tu, "on")), num (tu, "speed", .045), num (tu, "amt", 1), num (tu, "human", .3), num (tu, "flex", 0), num (tu, "natvib", .6) };
            j.fx = { num (fx, "pitch", 0), num (fx, "formant", 0), num (fx, "robot", 0), num (fx, "whisper", 0), num (fx, "vocoder", 0), num (fx, "octave", 0), num (fx, "octup", 0),
                     num (fx, "vib", 0), num (fx, "vibRate", 5.5) };
            j.harm = { js::get (h, "a").toString(), js::get (h, "b").toString(), num (h, "level", .55), num (h, "width", .7), num (h, "loose", .35) };
            j.mask = maskOf (S, ch);
            if (auto* ed = js::get (t, "edits").getArray())
                for (auto& e : *ed)
                    j.edits.push_back ({ static_cast<int> (num (e, "a", 0)), static_cast<int> (num (e, "b", 0)), num (e, "d", 0) });
            jobs.push_back (std::move (j));
        }
    if (jobs.empty())
        return;
    {
        const std::scoped_lock g (lock);
        for (auto& j : jobs)
        {
            // the newest settings win; the take on screen goes first
            queue.erase (std::remove_if (queue.begin(), queue.end(), [&j] (const Job& q) { return q.id == j.id; }), queue.end());
            if (j.id == first)
                queue.push_front (std::move (j));
            else
                queue.push_back (std::move (j));
        }
    }
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    notify();
}

void VocalProcessor::run()
{
    while (! threadShouldExit())
    {
        std::optional<Job> job;
        {
            const std::scoped_lock g (lock);
            if (! queue.empty())
            {
                job = std::move (queue.front());
                queue.pop_front();
            }
        }
        if (! job)
        {
            wait (500);
            continue;
        }
        const auto raw = TakeStore::shared().find (job->id);
        if (raw == nullptr)
            continue;
        const auto say = [this] (const juce::String& s)
        {
            juce::MessageManager::callAsync ([this, s] { if (onStatus) onStatus (s); });
        };
        Entry e;
        {
            const std::scoped_lock g (lock);
            if (auto it = entries.find (job->id); it != entries.end())
                e = it->second;
        }
        if (e.key == job->key)
            continue;
        if (e.cleanKey != job->cleanKey || e.clean.empty())
        {
            if (job->cleanOn)
            {
                say ("Cleaning up " + job->name);
                e.clean = dsp::vdsp::clean (raw->raw, raw->sampleRate, raw->pre.empty() ? nullptr : &raw->pre, job->clean, e.cleanInfo);
            }
            else
            {
                e.clean = raw->raw;
                e.cleanInfo = {};
            }
            e.cleanKey = job->cleanKey;
            e.an.reset();
        }
        if (! e.an)
        {
            say ("Finding the notes in " + job->name);
            e.an = dsp::analyzePitch (e.clean, raw->sampleRate);
        }
        auto proc = std::make_shared<TakeAudio>();
        proc->sampleRate = raw->sampleRate;
        if (dsp::vdsp::neutral (job->tune, job->fx, job->harm, job->cleanOn, job->breath, ! job->edits.empty()))
        {
            proc->raw = e.clean;
            dsp::vdsp::Tune off;
            off.on = false;
            e.curve = dsp::vdsp::shiftCurve (e.an->f0, e.an->hop, off, job->mask, {}, {});
        }
        else
        {
            say ("Tuning " + job->name);
            auto r = dsp::vdsp::process (e.clean, raw->sampleRate, e.an->f0, e.an->rms, e.an->hop, job->tune, job->fx, job->harm, job->cleanOn, job->breath, job->mask, job->edits);
            proc->raw = std::move (r.y);
            proc->right = std::move (r.y2);
            e.curve = std::move (r.curve);
        }
        e.proc = proc;
        e.key = job->key;
        {
            const std::scoped_lock g (lock);
            entries[job->id] = std::move (e);
        }
        juce::MessageManager::callAsync ([this]
        {
            if (onStatus)
                onStatus ({});
            if (onProcessed)
                onProcessed();
        });
    }
}
} // namespace bb::vocals
