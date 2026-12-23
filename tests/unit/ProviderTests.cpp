#include "assistant/Providers.h"
#include "model/JsValue.h"

#include <catch2/catch_test_macros.hpp>

#include <deque>

using namespace bb;

namespace
{
// A one-request-at-a-time HTTP server on localhost: it records each request and answers with the next
// canned response.
class FakeServer final : private juce::Thread
{
public:
    struct Request
    {
        juce::String line, headers, body;
    };
    FakeServer() : juce::Thread ("fake http")
    {
        REQUIRE (socket.createListener (0, "127.0.0.1"));
        startThread();
    }
    ~FakeServer() override
    {
        signalThreadShouldExit();
        socket.close();
        stopThread (3000);
    }
    juce::String url() const { return "http://127.0.0.1:" + juce::String (socket.getBoundPort()); }
    void answer (int status, const juce::String& contentType, const juce::String& body)
    {
        const juce::ScopedLock sl (lock);
        responses.push_back ("HTTP/1.1 " + juce::String (status) + (status == 200 ? " OK" : " Error") + "\r\nContent-Type: " + contentType
                             + "\r\nConnection: close\r\n\r\n" + body);
    }
    std::vector<Request> requests()
    {
        const juce::ScopedLock sl (lock);
        return seen;
    }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> c (socket.waitForNextConnection());
            if (c == nullptr)
                continue;
            // the request line and headers, then Content-Length bytes of body
            juce::MemoryBlock in;
            char buf[4096];
            juce::String text;
            int headerEnd = -1;
            while (headerEnd < 0)
            {
                if (c->waitUntilReady (true, 5000) != 1)
                    break;
                const int n = c->read (buf, sizeof (buf), false);
                if (n <= 0)
                    break;
                in.append (buf, static_cast<size_t> (n));
                text = in.toString();
                headerEnd = text.indexOf ("\r\n\r\n");
            }
            if (headerEnd < 0)
                continue;
            const auto head = text.substring (0, headerEnd);
            int len = 0;
            for (auto& l : juce::StringArray::fromLines (head))
                if (l.startsWithIgnoreCase ("content-length:"))
                    len = l.fromFirstOccurrenceOf (":", false, false).trim().getIntValue();
            const auto headBytes = static_cast<size_t> (head.getNumBytesAsUTF8() + 4);
            while (in.getSize() < headBytes + static_cast<size_t> (len))
            {
                if (c->waitUntilReady (true, 5000) != 1)
                    break;
                const int n = c->read (buf, sizeof (buf), false);
                if (n <= 0)
                    break;
                in.append (buf, static_cast<size_t> (n));
            }
            const auto body = juce::String::fromUTF8 (static_cast<const char*> (in.getData()) + headBytes, static_cast<int> (in.getSize() - headBytes));
            juce::String reply;
            {
                const juce::ScopedLock sl (lock);
                seen.push_back ({ head.upToFirstOccurrenceOf ("\r\n", false, false), head.fromFirstOccurrenceOf ("\r\n", false, false), body });
                if (! responses.empty())
                {
                    reply = responses.front();
                    responses.pop_front();
                }
            }
            c->write (reply.toRawUTF8(), static_cast<int> (reply.getNumBytesAsUTF8()));
            c->close();
        }
    }
    juce::StreamingSocket socket;
    juce::CriticalSection lock;
    std::deque<juce::String> responses;
    std::vector<Request> seen;
};

juce::String sse (std::initializer_list<const char*> datas)
{
    juce::String s;
    for (auto d : datas)
        s << "data: " << d << "\n\n";
    return s;
}

const std::vector<assistant::Message> conv { { "user", "RULES" }, { "user", "hello" }, { "assistant", "hi" }, { "user", "make a trap beat" } };
} // namespace

TEST_CASE ("Providers: Claude streams text, sources and stop reasons", "[assistant][providers]")
{
    FakeServer server;
    server.answer (200, "text/event-stream",
                   "event: message_start\n" + sse ({ R"({"type":"message_start","message":{"id":"m"}})",
                                                     R"({"type":"content_block_start","index":0,"content_block":{"type":"web_search_tool_result","content":[{"type":"web_search_result","url":"https://example.com/a","title":"A"}]}})",
                                                     R"({"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})",
                                                     R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Here is a beat.\n```actions\n"}})",
                                                     R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"[{\"do\":\"tempo\",\"bpm\":140}]\n```"}})",
                                                     R"({"type":"message_delta","delta":{"stop_reason":"end_turn"}})", R"({"type":"message_stop"})" }));
    auto p = assistant::makeProvider ({ "claude", "test-key", {}, server.url(), 5000 });
    int updates = 0;
    const auto r = p->send (conv, { true, "default" }, [&] (const juce::String&) { ++updates; });
    CHECK (updates == 2);
    CHECK (r.text.contains ("Here is a beat."));
    CHECK (assistant::parseActs (assistant::split (r.text).raw).size() == 1);
    REQUIRE (r.sources.size() == 1);
    CHECK (js::get (r.sources[0], "url").toString() == "https://example.com/a");
    CHECK_FALSE (r.truncated);
    const auto req = server.requests().at (0);
    CHECK (req.line.startsWith ("POST /v1/messages"));
    CHECK (req.headers.containsIgnoreCase ("x-api-key: test-key"));
    CHECK (req.headers.containsIgnoreCase ("anthropic-version: 2026-10-21"));
    CHECK (req.headers.containsIgnoreCase ("anthropic-beta: server-side-fallback-2026-07-01"));
    const auto body = juce::JSON::parse (req.body);
    CHECK (js::get (body, "model").toString() == "claude-sonnet-5-5");
    CHECK (js::get (body, "fallbacks").toString() == "default");
    CHECK (js::get (js::get (body, "system")[0], "text").toString() == "RULES");
    CHECK (js::get (js::get (body, "tools")[0], "type").toString() == "web_search_20260318");
    // the turns alternate: the two user turns at the start became one
    CHECK (js::get (body, "messages").getArray()->size() == 3);
    CHECK (js::get (js::get (body, "messages")[0], "content").toString() == "hello");

    // the quick tier, a refusal and a cut-off reply
    server.answer (200, "text/event-stream", sse ({ R"({"type":"message_delta","delta":{"stop_reason":"refusal"}})" }));
    try
    {
        p->send (conv, { false, "quick" }, [] (const juce::String&) {});
        FAIL ("no error");
    }
    catch (const assistant::ProviderError& e)
    {
        CHECK (e.code == "refused");
    }
    CHECK (js::get (juce::JSON::parse (server.requests().at (1).body), "model").toString() == "claude-haiku-5-5");
    CHECK_FALSE (server.requests().at (1).headers.containsIgnoreCase ("anthropic-beta"));
    server.answer (200, "text/event-stream", sse ({ R"({"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Long"}})",
                                                    R"({"type":"message_delta","delta":{"stop_reason":"max_tokens"}})" }));
    CHECK (p->send (conv, {}, [] (const juce::String&) {}).truncated);
}

TEST_CASE ("Providers: errors become the user's words", "[assistant][providers]")
{
    FakeServer server;
    server.answer (401, "application/json", R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})");
    server.answer (429, "application/json", R"({"error":{"code":429,"message":"Quota exceeded","status":"RESOURCE_EXHAUSTED"}})");
    server.answer (529, "application/json", R"({"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})");
    auto claude = assistant::makeProvider ({ "claude", "bad", {}, server.url(), 5000 });
    auto gemini = assistant::makeProvider ({ "gemini", "bad", "gemini-test-flash", server.url(), 5000 });
    const auto codeOf = [] (assistant::Provider& p)
    {
        try
        {
            p.send (conv, {}, [] (const juce::String&) {});
        }
        catch (const assistant::ProviderError& e)
        {
            return e.code;
        }
        return juce::String ("none");
    };
    CHECK (codeOf (*claude) == "auth");
    CHECK (codeOf (*gemini) == "rate_limited");
    CHECK (codeOf (*claude) == "overloaded");
    CHECK (assistant::errorText (assistant::ProviderError { "auth", {} }, "Claude").contains ("didn't accept the API key"));
    // nothing listening
    auto local = assistant::makeProvider ({ "local", {}, "m", "http://127.0.0.1:9", 2000 });
    CHECK (codeOf (*local) == "network");
    CHECK (local->test().contains ("Couldn't reach the local model"));
}

TEST_CASE ("Providers: Gemini and a local model stream their own formats", "[assistant][providers]")
{
    FakeServer server;
    server.answer (200, "text/event-stream",
                   sse ({ R"({"candidates":[{"content":{"role":"model","parts":[{"text":"thinking...","thought":true},{"text":"Where is "}]}}]})",
                          R"({"candidates":[{"content":{"role":"model","parts":[{"text":"the mixer? Here."}]},"finishReason":"MAX_TOKENS","groundingMetadata":{"groundingChunks":[{"web":{"uri":"https://x.org","title":"X"}}]}}]})" }));
    auto g = assistant::makeProvider ({ "gemini", "gk", "gemini-test-flash", server.url(), 5000 });
    const auto r = g->send (conv, { true, "default" }, [] (const juce::String&) {});
    CHECK (r.text == "Where is the mixer? Here.");
    CHECK (r.truncated);
    CHECK (r.sources.size() == 1);
    const auto req = server.requests().at (0);
    INFO (req.line.toStdString());
    CHECK (req.line.startsWith ("POST /v1beta/models/gemini-test-flash:streamGenerateContent?alt=sse"));
    CHECK (req.headers.containsIgnoreCase ("x-goog-api-key: gk"));
    const auto body = juce::JSON::parse (req.body);
    CHECK (js::get (js::get (js::get (body, "systemInstruction"), "parts")[0], "text").toString() == "RULES");
    CHECK (js::get (js::get (body, "contents")[1], "role").toString() == "model");
    CHECK (js::has (js::get (body, "tools")[0], "google_search"));

    server.answer (200, "text/event-stream", sse ({ R"({"choices":[{"delta":{"role":"assistant","content":"Make "}}]})",
                                                    R"({"choices":[{"delta":{"content":"a beat."},"finish_reason":"stop"}]})", "[DONE]" }));
    auto l = assistant::makeProvider ({ "local", {}, "llama-test", server.url() + "/v1", 5000 });
    CHECK (l->send (conv, {}, [] (const juce::String&) {}).text == "Make a beat.");
    const auto lreq = server.requests().at (1);
    CHECK (lreq.line.startsWith ("POST /v1/chat/completions"));
    const auto lb = juce::JSON::parse (lreq.body);
    CHECK (js::get (js::get (lb, "messages")[0], "role").toString() == "system");
    CHECK (js::get (lb, "model").toString() == "llama-test");
    CHECK_FALSE (lreq.headers.containsIgnoreCase ("authorization"));
}

TEST_CASE ("Providers: Gemini's free plan, busy times and older models", "[assistant][providers]")
{
    FakeServer server;
    const auto ok = [&server] (const char* text) { server.answer (200, "text/event-stream", "data: {\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"" + juce::String (text) + "\"}]},\"finishReason\":\"STOP\"}]}\n\n"); };
    const auto list = [&server] { server.answer (200, "application/json", R"({"models":[{"name":"models/gemini-3.6-flash","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-3.8-flash","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-3.5-flash-lite","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-3.9-flash-preview","supportedGenerationMethods":["generateContent"]}]})"); };
    const auto make = [&server] (const char* key) { return assistant::makeProvider ({ "gemini", key, {}, server.url(), 5000 }); };
    const auto none = [] (const juce::String&) {};
    const auto body = [&server] (size_t i) { return juce::JSON::parse (server.requests().at (i).body); };

    // web research isn't in the free plan: it answers without, and remembers
    list();
    server.answer (429, "application/json", R"({"error":{"code":429,"message":"You exceeded your current quota","status":"RESOURCE_EXHAUSTED"}})");
    ok ("From memory.");
    auto r = make ("free")->send (conv, { true, "default" }, none);
    CHECK (r.text == "From memory.");
    CHECK_FALSE (r.searched);
    CHECK (server.requests().at (1).line.contains ("gemini-3.8-flash:"));
    CHECK (js::has (body (1), "tools"));
    CHECK_FALSE (js::has (body (2), "tools"));
    CHECK (js::get (js::get (js::get (body (2), "generationConfig"), "thinkingConfig"), "thinkingLevel").toString() == "low");
    ok ("Again.");
    r = make ("free")->send (conv, { true, "default" }, none); // (no list of models, no search this time)
    CHECK (server.requests().size() == 4);
    CHECK_FALSE (js::has (body (3), "tools"));
    CHECK_FALSE (r.searched);
    // a question goes to the light model
    ok ("There.");
    make ("free")->send (conv, { false, "quick" }, none);
    CHECK (server.requests().at (4).line.contains ("gemini-3.5-flash-lite:"));

    // busy twice: the light model answers
    server.answer (503, "application/json", R"({"error":{"code":503,"message":"The model is overloaded","status":"UNAVAILABLE"}})");
    server.answer (503, "application/json", R"({"error":{"code":503,"message":"The model is overloaded","status":"UNAVAILABLE"}})");
    ok ("Light.");
    CHECK (make ("free")->send (conv, {}, none).text == "Light.");
    CHECK (server.requests().at (7).line.contains ("gemini-3.5-flash-lite:"));

    // a model that doesn't know the thinking setting
    server.answer (400, "application/json", R"({"error":{"code":400,"message":"Thinking level is not supported for this model.","status":"INVALID_ARGUMENT"}})");
    ok ("Plain.");
    CHECK (assistant::makeProvider ({ "gemini", "old", "gemini-2.5-flash", server.url(), 5000 })->send (conv, {}, none).text == "Plain.");
    CHECK_FALSE (js::has (js::get (body (9), "generationConfig"), "thinkingConfig"));

    // out of everything: it says so
    server.answer (429, "application/json", R"({"error":{"code":429,"message":"Quota","status":"RESOURCE_EXHAUSTED"}})");
    server.answer (429, "application/json", R"({"error":{"code":429,"message":"Quota","status":"RESOURCE_EXHAUSTED"}})");
    try
    {
        make ("free")->send (conv, {}, none);
        FAIL ("no error");
    }
    catch (const assistant::ProviderError& e)
    {
        CHECK (e.code == "rate_limited");
    }
}
