#pragma once

#include "assistant/Providers.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace bb::platform
{
class HiddenProcess;
}

// The offline AI: a free language model (Qwen3.5 4B, Apache-2.0) run on this computer by llama.cpp (MIT). Both are
// downloaded once, when the user asks for it, and nothing said to it leaves the computer. It understands what a
// sentence asks for and says it in the built-in helper's own commands (a grammar allows nothing else); the helper
// carries them out (assistant::carryOut). Questions get a short written answer.
namespace bb::assistant
{
struct OfflineReply
{
    juce::StringArray commands; // empty: it is a question, or nothing is asked for
};

class OfflineAi
{
public:
    explicit OfflineAi (const juce::File& folder);
    ~OfflineAi();

    void useFolder (const juce::File& f) { folder = f; } // for the self-tests, before anything else
    static juce::int64 downloadBytes();
    bool installed() const;
    // waits until it is there (not on the message thread); progress: 0 to 1 and what it is doing
    juce::Result install (const std::atomic<bool>& stop, const std::function<void (double, const juce::String&)>& progress);
    juce::Result remove(); // its files

    // These wait for the answer: call them from a worker thread. They throw ProviderError.
    void start (bool graphicsCard); // gets it ready, if it isn't
    // before: what was said last and what came of it ("turn up the Kick"), so "a bit more" means something
    OfflineReply understand (const juce::String& text, const juce::var& project, const juce::String& before = {});
    juce::String answer (const juce::String& question, const juce::var& project, const std::vector<Message>& history, const std::function<void (const juce::String&)>& onText);
    void cancel(); // from any thread: the current answer stops
    void stop();   // frees its memory
    bool ready() const { return isReady; }
    juce::uint32 lastUsed() const { return used; } // Time::getMillisecondCounter

    // the instructions, for tests
    static juce::String songLine (const juce::var& project);
    static juce::String grammarFor (const juce::var& project);
    static juce::StringArray commandsIn (const juce::String& reply);

private:
    class Client;
    juce::File serverFile() const, modelFile() const;
    juce::File folder;
    std::unique_ptr<Client> client;
    std::unique_ptr<platform::HiddenProcess> process;
    juce::CriticalSection starting, asking; // (one at a time)
    std::atomic<bool> isReady { false }, cancelled { false };
    std::atomic<juce::uint32> used { 0 };
};

// The app's one offline AI, shared by the assistant and the settings (juce::SharedResourcePointer). It downloads in the
// background, wakes up when it's needed and goes back to sleep when it hasn't been for a while.
class OfflineAiHome final : private juce::Timer
{
public:
    OfflineAiHome();
    ~OfflineAiHome() override;
    OfflineAi ai;

    void download();     // in the background; its state is below
    void stopDownload();
    bool downloading() const { return busy; }
    double progress() const { return done; }   // 0 to 1
    juce::String doing() const;                // "Downloading", "Checking"
    juce::String problem() const;              // why the last download didn't work; empty when it did
    std::function<void()> onInstalled;         // on the message thread
    void wake (bool graphicsCard);             // gets it ready in the background, so the first answer comes quickly

private:
    void timerCallback() override;
    std::thread loader, waker;
    std::atomic<bool> busy { false }, halt { false }, waking { false }, finished { false };
    std::atomic<double> done { 0 };
    juce::CriticalSection lock;
    juce::String what, wrong;
};
} // namespace bb::assistant
