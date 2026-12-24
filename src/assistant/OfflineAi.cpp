#include "assistant/OfflineAi.h"

#include "BinaryData.h"
#include "assistant/HelperWords.h"
#include "io/Download.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "platform/AppPaths.h"
#include "platform/HiddenProcess.h"

namespace bb::assistant
{
using js::get, js::set, js::obj;
using juce::String;
using words::catOf, words::drumCats;
namespace
{

// Fixed versions, checked against their fingerprints: nothing else is ever run.
const io::FileOffer runtime { "https://github.com/ggml-org/llama.cpp/releases/download/b13368/llama-b13368-bin-win-vulkan-x64.zip", "77549767d85ad0fa04d8c5823394baad7b24ee032e2f444b065c65d51e125a07", 0 };
const io::FileOffer brain { "https://huggingface.co/unsloth/Qwen3.5-4B-GGUF/resolve/e87f176479d0855a907a41277aca2f8ee7a09523/Qwen3.5-4B-Q4_K_M.gguf",
                            "00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4", 2740937888 };
constexpr juce::int64 runtimeBytes = 30696248;
const char* const runtimeFolder = "llama-b13368";

io::FileOffer runtimeOffer()
{
    auto o = runtime;
    o.bytes = runtimeBytes;
    return o;
}

// a channel's name as the model may write it: what splits commands, and what a grammar can't hold, left out
String plain (const juce::var& channel)
{
    const auto n = get (channel, "name").toString().replaceCharacters (";\"\\\r\n\t", "      ").trim();
    return n.isEmpty() ? String ("Channel") : n.substring (0, 40);
}

const juce::Array<juce::var>& channelsOf (const juce::var& project)
{
    static const juce::Array<juce::var> none;
    const auto* a = get (project, "channels").getArray();
    return a != nullptr ? *a : none;
}
} // namespace

// llama.cpp's server speaks the OpenAI way, on this computer only
class OfflineAi::Client final : public Provider
{
public:
    Client (int p, String k) : port (p), key (std::move (k)) { timeoutMs = 180000; }
    String name() const override { return "Offline AI"; }
    bool canSearch() const override { return false; }
    ProviderReply send (const std::vector<Message>& conv, const SendOptions&, const std::function<void (const String&)>& onText) override { return ask (conv, {}, 500, .4, onText); }

    ProviderReply ask (const std::vector<Message>& conv, const String& grammar, int longest, double temperature, const std::function<void (const String&)>& onText)
    {
        juce::Array<juce::var> msgs;
        for (auto& m : conv)
            msgs.add (obj ({ { "role", m.role }, { "content", m.content } }));
        auto body = obj ({ { "messages", msgs }, { "stream", true }, { "temperature", temperature }, { "max_tokens", longest }, { "cache_prompt", true }, { "chat_template_kwargs", obj ({ { "enable_thinking", false } }) } });
        if (grammar.isNotEmpty())
            set (body, "grammar", grammar);
        ProviderReply r;
        const auto h = post (url ("/v1/chat/completions"), "Content-Type: application/json\r\nAuthorization: Bearer " + key + "\r\n", juce::JSON::toString (body, true), true, [&] (const String& line)
        {
            if (line.trim() == "[DONE]")
                return false;
            if (const auto t = get (get (get (juce::JSON::parse (line), "choices")[0], "delta"), "content"); t.isString())
            {
                r.text << t.toString();
                if (onText)
                    onText (r.text);
            }
            return true;
        });
        if (h.status >= 300)
            failFor (h);
        return r;
    }
    bool awake()
    {
        juce::WebInputStream s (juce::URL (url ("/health")), false);
        s.withConnectionTimeout (1500);
        return s.connect (nullptr) && s.getStatusCode() == 200;
    }

private:
    String url (const char* path) const { return "http://127.0.0.1:" + String (port) + path; }
    int port;
    String key;
};

OfflineAi::OfflineAi (const juce::File& f) : folder (f) {}
OfflineAi::~OfflineAi() { stop(); }

juce::int64 OfflineAi::downloadBytes() { return brain.bytes + runtimeBytes; }
juce::File OfflineAi::serverFile() const { return folder.getChildFile (runtimeFolder).getChildFile ("llama-server.exe"); }
juce::File OfflineAi::modelFile() const { return folder.getChildFile ("Qwen3.5-4B-Q4_K_M.gguf"); }
bool OfflineAi::installed() const { return serverFile().existsAsFile() && modelFile().getSize() == brain.bytes; }

juce::Result OfflineAi::install (const std::atomic<bool>& stopNow, const std::function<void (double, const String&)>& progress)
{
    if (! serverFile().existsAsFile())
    {
        const auto zip = folder.getChildFile ("runtime.zip");
        if (const auto r = io::download (runtimeOffer(), zip, stopNow, [&] (double p, bool) { progress (p * .01, "Downloading"); }); r.failed())
            return r;
        // (unpacked beside its place, so half a runtime is never taken for a whole one)
        const auto fresh = folder.getChildFile (String (runtimeFolder) + ".new");
        fresh.deleteRecursively();
        {
            juce::ZipFile z (zip);
            if (const auto r = z.uncompressTo (fresh); r.failed())
                return juce::Result::fail ("The offline AI couldn't be unpacked: " + r.getErrorMessage());
        }
        zip.deleteFile();
        const auto place = folder.getChildFile (runtimeFolder);
        place.deleteRecursively();
        if (! fresh.moveFileTo (place) || ! serverFile().existsAsFile())
            return juce::Result::fail ("The offline AI couldn't be put in its place. An antivirus program may be holding on to it: try again in a minute.");
    }
    if (modelFile().getSize() != brain.bytes)
        if (const auto r = io::download (brain, modelFile(), stopNow, [&] (double p, bool checking) { progress (.01 + p * .99, checking ? "Checking" : "Downloading"); }); r.failed())
            return r;
    return juce::Result::ok();
}

juce::Result OfflineAi::remove()
{
    stop();
    return ! folder.exists() || folder.deleteRecursively() ? juce::Result::ok() : juce::Result::fail ("Some of its files couldn't be deleted from " + folder.getFullPathName() + ".");
}

void OfflineAi::start (bool graphicsCard)
{
    const juce::ScopedLock sl (starting);
    used = juce::Time::getMillisecondCounter();
    cancelled = false;
    if (isReady && process != nullptr && process->running())
        return;
    isReady = false;
    if (! installed())
        throw ProviderError { "model", "The offline AI isn't downloaded yet." };
    // on the graphics card first; when that doesn't work out, on the processor
    for (const bool card : graphicsCard ? std::vector<bool> { true, false } : std::vector<bool> { false })
    {
        process.reset();
        int port = 0;
        {
            juce::StreamingSocket s;
            if (s.createListener (0, "127.0.0.1"))
                port = s.getBoundPort();
        }
        if (port <= 0)
            throw ProviderError { "network", "no free port" };
        // (a key only this program knows, so no web page or other program can talk to it)
        const auto key = juce::Uuid().toString() + juce::Uuid().toString();
        juce::StringArray args { "-m", modelFile().getFullPathName(), "--host", "127.0.0.1", "--port", String (port), "-c", "6144", "-np", "1", "--no-webui", "-t", String (std::clamp (juce::SystemStats::getNumPhysicalCpus() / 2, 2, 8)) };
        if (card)
            args.addArray ({ "-ngl", "99" });
        else
            args.addArray ({ "--device", "none" });
        process = platform::HiddenProcess::start (serverFile(), args, { "LLAMA_API_KEY=" + key }, folder.getChildFile ("log.txt"));
        if (process == nullptr)
            continue;
        client = std::make_unique<Client> (port, key);
        const auto begun = juce::Time::getMillisecondCounter();
        while (process->running() && juce::Time::getMillisecondCounter() - begun < 120000)
        {
            if (cancelled)
            {
                process.reset();
                throw ProviderError { "cancelled", {} };
            }
            if (client->awake())
            {
                isReady = true;
                used = juce::Time::getMillisecondCounter();
                return;
            }
            juce::Thread::sleep (150);
        }
    }
    process.reset();
    throw ProviderError { "model", "The offline AI didn't start." };
}

void OfflineAi::stop()
{
    cancel();
    const juce::ScopedLock sl (starting);
    isReady = false;
    process.reset();
}

void OfflineAi::cancel()
{
    cancelled = true;
    if (isReady && client != nullptr)
        client->cancel();
}

String OfflineAi::songLine (const juce::var& S)
{
    // what each channel is for: the names alone often don't say
    static const juce::StringArray chordCats { "Pads", "Keys", "Chords & Stabs" }, bassCats { "Bass", "808s" };
    juce::StringArray drums, others;
    bool chords = false, melody = false;
    for (auto& c : channelsOf (S))
    {
        const auto cat = catOf (c), n = plain (c);
        if (drumCats().contains (cat))
            drums.add (n);
        else if (bassCats.contains (cat))
            others.add (n + String (n.equalsIgnoreCase ("bass") ? "" : " (the bass)"));
        else if (chordCats.contains (cat) && ! std::exchange (chords, true))
            others.add (n + " (it plays the chords)");
        else if (! chordCats.contains (cat) && cat != "Vocal Words" && cat != "FX" && ! std::exchange (melody, true))
            others.add (n + " (it plays the melody)");
        else
            others.add (n + (cat.isNotEmpty() ? " (" + cat + ")" : String()));
    }
    String list = drums.joinIntoString (", ") + (drums.isEmpty() ? String() : drums.size() == 1 ? String (" (a drum)") : " (these " + String (drums.size()) + " are the drums)");
    if (! others.isEmpty())
        list << String (list.isEmpty() ? "" : ", ") << others.joinIntoString (", ");
    double end = 0;
    if (const auto* clips = get (S, "clips").getArray())
        for (auto& k : *clips)
            end = std::max (end, js::toNumber (get (k, "s")) + model::clipLen (S, k));
    const auto key = model::noteNames()[juce::roundToInt (js::toNumber (get (S, "key"))) % 12] + " " + get (S, "scale").toString();
    return "The song now: " + String (juce::roundToInt (js::toNumber (get (S, "bpm")))) + " BPM, " + key + ", " + String (juce::roundToInt (std::ceil (end / 16))) + " bars. Channels: " + (list.isEmpty() ? String ("none yet") : list)
           + ". There is no other channel.";
}

String OfflineAi::grammarFor (const juce::var& S)
{
    juce::StringArray names;
    for (auto& c : channelsOf (S))
        names.addIfNotAlreadyThere ("\"" + plain (c) + "\"");
    if (names.isEmpty())
        names.add ("\"Kick\"");
    return String::fromUTF8 (BinaryData::offlineaigrammar_txt, BinaryData::offlineaigrammar_txtSize).replace ("@CH@", names.joinIntoString (" | "));
}

juce::StringArray OfflineAi::commandsIn (const String& reply)
{
    juce::StringArray out;
    for (auto& c : juce::StringArray::fromTokens (reply, ";", ""))
        if (const auto t = c.trim(); t.isNotEmpty() && t != "answer")
            // ("make everything brighter" is a mood in the helper's words; all channels is the sound)
            out.add (t.startsWith ("make everything ") ? "make all channels " + t.fromFirstOccurrenceOf ("everything ", false, false) : t);
    return out;
}

OfflineReply OfflineAi::understand (const String& text, const juce::var& project, const String& before)
{
    const juce::ScopedLock sl (asking);
    if (cancelled || client == nullptr)
        throw ProviderError { "cancelled", {} };
    used = juce::Time::getMillisecondCounter();
    // (the instructions first and always the same, so they are only read once)
    const auto user = songLine (project) + "\n\n" + (before.isNotEmpty() ? "Just before: " + before + "\n\n" : String()) + "The musician says: " + text.substring (0, 1500);
    const std::vector<Message> conv { { "system", String::fromUTF8 (BinaryData::offlineai_txt, BinaryData::offlineai_txtSize).trimEnd() }, { "user", user } };
    const auto r = client->ask (conv, grammarFor (project), 140, 0, nullptr);
    used = juce::Time::getMillisecondCounter();
    return { commandsIn (r.text) };
}

String OfflineAi::answer (const String& question, const juce::var& project, const std::vector<Message>& history, const std::function<void (const String&)>& onText)
{
    const juce::ScopedLock sl (asking);
    if (cancelled || client == nullptr)
        throw ProviderError { "cancelled", {} };
    used = juce::Time::getMillisecondCounter();
    std::vector<Message> conv { { "system",
                                  "You are the assistant inside Beatbench, a program for making beats on Windows. It has a channel rack with steps, a piano roll, a playlist, a mixer, a browser with sounds, a sampler and vocal recording. "
                                  "Answer the musician's question about music or beat making in plain, friendly words for a beginner, in at most 100 words. Give your honest opinion when asked. "
                                  "Do not say that you changed anything: you only answer. If you don't know where something is in the program, say so instead of guessing.\n\n"
                                      + songLine (project) } };
    // (the last few turns, short)
    const size_t from = history.size() > 5 ? history.size() - 5 : 0;
    for (size_t i = from; i < history.size(); ++i)
        if (i + 1 < history.size() || history[i].content != question)
            if (conv.back().role != history[i].role && (conv.size() > 1 || history[i].role == "user"))
                conv.push_back ({ history[i].role, history[i].content.substring (0, 600) });
    if (conv.back().role == "user")
        conv.pop_back();
    conv.push_back ({ "user", question.substring (0, 1500) });
    const auto r = client->ask (conv, {}, 350, .5, onText);
    used = juce::Time::getMillisecondCounter();
    return r.text.trim();
}

// --------------------------------------------------------------------------------------------
OfflineAiHome::OfflineAiHome() : ai (platform::getLocalDataDir().getChildFile ("offline-ai")) { startTimer (500); }

OfflineAiHome::~OfflineAiHome()
{
    stopTimer();
    halt = true;
    ai.stop();
    if (loader.joinable())
        loader.join();
    if (waker.joinable())
        waker.join();
}

String OfflineAiHome::doing() const
{
    const juce::ScopedLock sl (lock);
    return what;
}

String OfflineAiHome::problem() const
{
    const juce::ScopedLock sl (lock);
    return wrong;
}

void OfflineAiHome::download()
{
    if (busy.exchange (true))
        return;
    if (loader.joinable())
        loader.join();
    halt = false;
    done = 0;
    {
        const juce::ScopedLock sl (lock);
        what = "Downloading";
        wrong.clear();
    }
    loader = std::thread ([this]
    {
        const auto r = ai.install (halt, [this] (double p, const String& w)
        {
            done = p;
            const juce::ScopedLock sl (lock);
            what = w;
        });
        {
            const juce::ScopedLock sl (lock);
            wrong = r.failed() ? r.getErrorMessage() : String();
        }
        busy = false;
        finished = r.wasOk();
    });
}

void OfflineAiHome::stopDownload() { halt = true; }

void OfflineAiHome::wake (bool graphicsCard)
{
    if (ai.ready() || ! ai.installed() || waking.exchange (true))
        return;
    if (waker.joinable())
        waker.join();
    waker = std::thread ([this, graphicsCard]
    {
        try
        {
            ai.start (graphicsCard);
            ai.understand ("hello", juce::var()); // (reads the instructions, so the first real question doesn't wait for it)
        }
        catch (const ProviderError&)
        {
            // (said when it is really asked something)
        }
        waking = false;
    });
}

void OfflineAiHome::timerCallback()
{
    if (finished.exchange (false) && onInstalled)
        onInstalled();
    // ten quiet minutes: its memory is better used otherwise
    if (ai.ready() && ! waking && juce::Time::getMillisecondCounter() - ai.lastUsed() > 10 * 60 * 1000)
        ai.stop();
}
} // namespace bb::assistant
