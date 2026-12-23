#pragma once

#include "assistant/Prompt.h"

#include <atomic>
#include <exception>
#include <string>
#include <functional>
#include <memory>

// AI providers for the assistant (plan: Assistant > Native design). Each takes the same conversation
// (buildInput: the rules first, then the turns) and streams back text that may end in an ```actions
// block. send() blocks: call it from a worker thread; cancel() may be called from any thread.
namespace bb::assistant
{
struct SendOptions
{
    bool webSearch = false;
    juce::String tier = "default"; // "quick" for questions, "default" for making things
};

struct ProviderReply
{
    juce::String text;
    bool truncated = false;          // the reply hit the length limit
    juce::Array<juce::var> sources;  // {url, title} from web research
    bool searched = true;            // false: web research was asked for, but the provider's plan has none
};

struct ProviderError : std::exception
{
    // auth, rate_limited, overloaded, too_large, refused, empty, network, cancelled, model, http
    juce::String code;
    juce::String detail; // the provider's own message, when it gave one
    ProviderError (juce::String c, juce::String d) : code (std::move (c)), detail (std::move (d)), text ((code + ": " + detail).toStdString()) {}
    const char* what() const noexcept override { return text.c_str(); }

private:
    std::string text;
};

struct ProviderConfig
{
    juce::String kind;       // gemini, claude, local
    juce::String key;        // never logged or saved with the settings
    juce::String model;      // empty: the provider's default
    juce::String baseUrl;    // empty: the provider's own (local: the user's endpoint, e.g. http://localhost:11434/v1)
    int timeoutMs = 60000;   // to connect and between pieces of the reply
};

class Provider
{
public:
    virtual ~Provider() = default;
    virtual juce::String name() const = 0;   // for the line under the chat box
    virtual bool canSearch() const = 0;
    // the reply, streamed to onText as it grows (the whole text so far); throws ProviderError
    virtual ProviderReply send (const std::vector<Message>& conversation, const SendOptions& options, const std::function<void (const juce::String&)>& onText) = 0;
    // one tiny request: empty when it works, else what went wrong (for Settings > Test connection)
    juce::String test();
    void cancel();

protected:
    struct Http
    {
        int status = 0;
        juce::String errorBody; // the body of a failed request
    };
    // POST json to url with the headers; each SSE data line (or each line, when sse is false) goes to
    // onLine, which returns false to stop. Throws ProviderError for network failures and cancel.
    Http post (const juce::String& url, const juce::String& headers, const juce::String& json, bool sse, const std::function<bool (const juce::String&)>& onLine);
    juce::var fetchJson (const juce::String& url, const juce::String& headers);
    [[noreturn]] void failFor (const Http& h) const; // the HTTP error as a ProviderError
    int timeoutMs = 60000;
    std::atomic<bool> cancelled { false };

private:
    juce::CriticalSection lock;
    juce::WebInputStream* current = nullptr;
};

std::unique_ptr<Provider> makeProvider (const ProviderConfig& config);
juce::String defaultModel (const juce::String& kind, const juce::String& tier);
// what the user reads when a request fails (assistant.js COPY, per provider)
juce::String errorText (const ProviderError& e, const juce::String& providerName);
} // namespace bb::assistant
