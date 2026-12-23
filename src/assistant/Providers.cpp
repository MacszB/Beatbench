#include "assistant/Providers.h"

#include "model/JsValue.h"

#include <map>

namespace bb::assistant
{
namespace
{
using js::get, js::set, js::obj;

juce::String jsonOf (const juce::var& v) { return juce::JSON::toString (v, true); }

// the first message is the rules (assistant.js sends them as the first user turn); providers with a
// system field get them there
juce::String systemOf (const std::vector<Message>& c) { return c.empty() ? juce::String() : c.front().content; }
std::vector<Message> turnsOf (const std::vector<Message>& c)
{
    // the rest, with neighbouring turns of the same side joined (some providers want them to alternate)
    std::vector<Message> out;
    for (size_t i = 1; i < c.size(); ++i)
    {
        if (! out.empty() && out.back().role == c[i].role)
            out.back().content << "\n\n" << c[i].content;
        else
            out.push_back (c[i]);
    }
    return out;
}

// --------------------------------------------------------------------------------------------
// Claude: the Messages API, streamed
class Claude final : public Provider
{
public:
    explicit Claude (const ProviderConfig& c) : cfg (c) { timeoutMs = c.timeoutMs; }
    juce::String name() const override { return "Claude"; }
    bool canSearch() const override { return true; }

    ProviderReply send (const std::vector<Message>& conv, const SendOptions& o, const std::function<void (const juce::String&)>& onText) override
    {
        const auto model = o.tier == "quick" ? defaultModel ("claude", "quick") : cfg.model.isNotEmpty() ? cfg.model : defaultModel ("claude", "default");
        auto body = js::object();
        set (body, "model", model);
        set (body, "max_tokens", 16000);
        set (body, "stream", true);
        // the rules stay the same from message to message, so they are cached
        set (body, "system", juce::Array<juce::var> { obj ({ { "type", "text" }, { "text", systemOf (conv) }, { "cache_control", obj ({ { "type", "ephemeral" } }) } }) });
        juce::Array<juce::var> msgs;
        for (auto& m : turnsOf (conv))
            msgs.add (obj ({ { "role", m.role }, { "content", m.content } }));
        set (body, "messages", msgs);
        // a chat answer: little thinking for questions, a bit more for making parts
        set (body, "output_config", obj ({ { "effort", o.tier == "quick" ? "low" : "medium" } }));
        juce::String headers = "Content-Type: application/json\r\nx-api-key: " + cfg.key + "\r\nanthropic-version: 2026-10-21\r\n";
        // a declined request is re-run server-side on Anthropic's recommended fallback (models that support it)
        if (model.startsWith ("claude-sonnet-5-5") || model.startsWith ("claude-opus-5") || model.startsWith ("claude-fable-5"))
        {
            set (body, "fallbacks", "default");
            headers << "anthropic-beta: server-side-fallback-2026-07-01\r\n";
        }
        if (o.webSearch)
            set (body, "tools", juce::Array<juce::var> { obj ({ { "type", "web_search_20260318" }, { "name", "web_search" }, { "max_uses", 5 } }) });
        ProviderReply r;
        juce::String stop;
        ProviderError streamErr { {}, {} };
        const auto h = post (base() + "/v1/messages", headers, jsonOf (body), true, [&] (const juce::String& line)
        {
            const auto ev = juce::JSON::parse (line);
            const auto type = get (ev, "type").toString();
            if (type == "content_block_delta" && get (get (ev, "delta"), "type").toString() == "text_delta")
            {
                r.text << get (get (ev, "delta"), "text").toString();
                onText (r.text);
            }
            else if (type == "content_block_start")
            {
                // web research: the pages it found
                const auto b = get (ev, "content_block");
                if (get (b, "type").toString() == "web_search_tool_result")
                    if (auto* list = get (b, "content").getArray())
                        for (auto& x : *list)
                            if (get (x, "type").toString() == "web_search_result")
                                r.sources.add (obj ({ { "url", get (x, "url") }, { "title", get (x, "title") } }));
                if (get (b, "type").toString() == "text" && r.text.isNotEmpty() && ! r.text.endsWith ("\n"))
                    r.text << "\n"; // text after a search starts a new paragraph
            }
            else if (type == "message_delta")
                stop = get (get (ev, "delta"), "stop_reason").toString();
            else if (type == "error")
            {
                const auto t = get (get (ev, "error"), "type").toString();
                streamErr = ProviderError { t == "overloaded_error" ? "overloaded" : t == "rate_limit_error" ? "rate_limited" : "http", get (get (ev, "error"), "message").toString() };
                return false;
            }
            return true;
        });
        if (h.status >= 300)
            failFor (h);
        if (streamErr.code.isNotEmpty())
            throw streamErr;
        if (stop == "refusal")
            throw ProviderError { "refused", {} };
        r.truncated = stop == "max_tokens";
        if (r.text.trim().isEmpty())
            throw ProviderError { "empty", {} };
        return r;
    }

private:
    juce::String base() const { return cfg.baseUrl.isNotEmpty() ? cfg.baseUrl.trimCharactersAtEnd ("/") : juce::String ("https://api.anthropic.com"); }
    ProviderConfig cfg;
};

// --------------------------------------------------------------------------------------------
// Gemini: generateContent, streamed as server-sent events; Google Search grounding for research
class Gemini final : public Provider
{
public:
    explicit Gemini (const ProviderConfig& c) : cfg (c) { timeoutMs = c.timeoutMs; }
    juce::String name() const override { return "Gemini"; }
    bool canSearch() const override { return true; }

    ProviderReply send (const std::vector<Message>& conv, const SendOptions& o, const std::function<void (const juce::String&)>& onText) override
    {
        auto& k = known();
        Models m;
        if (cfg.model.isEmpty())
            m = models();
        // questions go to the light model, which answers at once
        auto model = cfg.model.isNotEmpty() ? cfg.model.replace ("models/", "") : o.tier == "quick" && m.lite.isNotEmpty() ? m.lite : m.main;
        bool search = o.webSearch && ! k.noSearch, waited = false, plain = false;
        for (;;)
        {
            bool started = false;
            try
            {
                auto r = once (conv, model, search, ! (plain || k.noThinking), [&] (const juce::String& t)
                {
                    started = started || t.isNotEmpty();
                    onText (t);
                });
                k.noSearch = k.noSearch || (o.webSearch && ! search);
                k.noThinking = k.noThinking || plain;
                r.searched = search;
                return r;
            }
            catch (const ProviderError& e)
            {
                if (started || cancelled || e.code == "cancelled" || e.code == "refused" || e.code == "network" || e.code == "too_large")
                    throw;
                // Google's free plan has no web search: it turns such a request down, so ask without
                if (search && e.code != "overloaded")
                    search = false;
                // (older models don't know the setting)
                else if (! plain && ! k.noThinking && e.code == "http" && e.detail.containsIgnoreCase ("thinking"))
                    plain = true;
                else if (e.code == "overloaded" && ! waited)
                {
                    waited = true;
                    for (int i = 0; i < 12 && ! cancelled; ++i)
                        juce::Thread::sleep (100);
                    if (cancelled)
                        throw ProviderError { "cancelled", {} };
                }
                // busy, or its limit is reached: the light model has a limit of its own
                else if ((e.code == "overloaded" || e.code == "rate_limited" || e.code == "model" || e.code == "empty") && m.lite.isNotEmpty() && model != m.lite)
                    model = m.lite;
                else
                    throw;
            }
        }
    }

private:
    struct Models
    {
        juce::String main, lite;
    };
    // what was found out about a key; a provider is made for every message
    struct Known
    {
        std::atomic<bool> noSearch { false }, noThinking { false };
        Models models;
    };
    static juce::CriticalSection& knownLock()
    {
        static juce::CriticalSection l;
        return l;
    }
    Known& known() const
    {
        static std::map<juce::int64, Known> all;
        const juce::ScopedLock sl (knownLock());
        return all[(base() + cfg.key + cfg.model).hashCode64()];
    }
    juce::String base() const { return cfg.baseUrl.isNotEmpty() ? cfg.baseUrl.trimCharactersAtEnd ("/") : juce::String ("https://generativelanguage.googleapis.com"); }

    ProviderReply once (const std::vector<Message>& conv, const juce::String& model, bool search, bool brief, const std::function<void (const juce::String&)>& onText)
    {
        auto body = js::object();
        set (body, "systemInstruction", obj ({ { "parts", juce::Array<juce::var> { obj ({ { "text", systemOf (conv) } }) } } }));
        juce::Array<juce::var> contents;
        for (auto& m : turnsOf (conv))
            contents.add (obj ({ { "role", m.role == "assistant" ? "model" : "user" }, { "parts", juce::Array<juce::var> { obj ({ { "text", m.content } }) } } }));
        set (body, "contents", contents);
        auto gen = obj ({ { "maxOutputTokens", 16000 } });
        // a chat answer needs little thinking, and thinking is what takes the time
        if (brief)
            set (gen, "thinkingConfig", obj ({ { "thinkingLevel", "low" } }));
        set (body, "generationConfig", gen);
        if (search)
            set (body, "tools", juce::Array<juce::var> { obj ({ { "google_search", js::object() } }) });
        const auto headers = "Content-Type: application/json\r\nx-goog-api-key: " + cfg.key + "\r\n";
        ProviderReply r;
        juce::String finish;
        const auto h = post (base() + "/v1beta/models/" + model + ":streamGenerateContent?alt=sse", headers, jsonOf (body), true, [&] (const juce::String& line)
        {
            const auto ev = juce::JSON::parse (line);
            const auto cand = get (ev, "candidates")[0];
            if (auto* parts = get (get (cand, "content"), "parts").getArray())
                for (auto& p : *parts)
                    if (! js::truthy (get (p, "thought")) && get (p, "text").isString())
                        r.text << get (p, "text").toString();
            if (auto* chunks = get (get (cand, "groundingMetadata"), "groundingChunks").getArray())
                for (auto& ch : *chunks)
                    if (const auto w = get (ch, "web"); js::truthy (w))
                        r.sources.add (obj ({ { "url", get (w, "uri") }, { "title", get (w, "title") } }));
            if (js::truthy (get (cand, "finishReason")))
                finish = get (cand, "finishReason").toString();
            if (const auto fb = get (get (ev, "promptFeedback"), "blockReason"); js::truthy (fb))
                finish = "SAFETY";
            onText (r.text);
            return true;
        });
        if (h.status >= 300)
            failFor (h);
        if (finish == "SAFETY" || finish == "PROHIBITED_CONTENT" || finish == "BLOCKLIST" || finish == "SPII")
            throw ProviderError { "refused", {} };
        r.truncated = finish == "MAX_TOKENS";
        if (r.text.trim().isEmpty())
            throw ProviderError { "empty", {} };
        return r;
    }

    // the newest plain Flash model and the newest light one from the models list (asked for once), else Google's alias
    Models models()
    {
        auto& k = known();
        {
            const juce::ScopedLock sl (knownLock());
            if (k.models.main.isNotEmpty())
                return k.models;
        }
        Models m { defaultModel ("gemini", "default"), {} };
        try
        {
            const auto list = fetchJson (base() + "/v1beta/models?pageSize=1000", "x-goog-api-key: " + cfg.key + "\r\n");
            double main = -1, lite = -1;
            if (auto* ms = js::get (list, "models").getArray())
                for (auto& x : *ms)
                {
                    const auto id = js::get (x, "name").toString().fromFirstOccurrenceOf ("models/", false, false);
                    bool can = false;
                    if (auto* ways = js::get (x, "supportedGenerationMethods").getArray())
                        can = ways->contains ("generateContent");
                    // stable models that write text: no image, audio, live, TTS or preview builds
                    if (! can || ! id.startsWith ("gemini-") || ! id.contains ("flash"))
                        continue;
                    bool skip = false;
                    for (auto w : { "image", "audio", "live", "tts", "preview", "exp", "thinking", "8b", "latest" })
                        skip = skip || id.containsIgnoreCase (w);
                    if (skip)
                        continue;
                    const double ver = id.fromFirstOccurrenceOf ("gemini-", false, false).getDoubleValue();
                    const bool light = id.contains ("lite");
                    if (ver > (light ? lite : main))
                    {
                        (light ? lite : main) = ver;
                        (light ? m.lite : m.main) = id;
                    }
                }
            const juce::ScopedLock sl (knownLock());
            k.models = m;
        }
        catch (const ProviderError&)
        {
        }
        return m;
    }
    ProviderConfig cfg;
};

// --------------------------------------------------------------------------------------------
// A local model behind any OpenAI-compatible endpoint (Ollama, LM Studio, llama.cpp server ...)
class Local final : public Provider
{
public:
    explicit Local (const ProviderConfig& c) : cfg (c) { timeoutMs = std::max (c.timeoutMs, 180000); } // local models can take a while to load
    juce::String name() const override { return "Local model"; }
    bool canSearch() const override { return false; }

    ProviderReply send (const std::vector<Message>& conv, const SendOptions&, const std::function<void (const juce::String&)>& onText) override
    {
        auto body = js::object();
        set (body, "model", modelName());
        set (body, "stream", true);
        juce::Array<juce::var> msgs { obj ({ { "role", "system" }, { "content", systemOf (conv) } }) };
        for (auto& m : turnsOf (conv))
            msgs.add (obj ({ { "role", m.role }, { "content", m.content } }));
        set (body, "messages", msgs);
        juce::String headers = "Content-Type: application/json\r\n";
        if (cfg.key.isNotEmpty())
            headers << "Authorization: Bearer " << cfg.key << "\r\n";
        ProviderReply r;
        juce::String finish;
        const auto h = post (base() + "/chat/completions", headers, jsonOf (body), true, [&] (const juce::String& line)
        {
            if (line.trim() == "[DONE]")
                return false;
            const auto ev = juce::JSON::parse (line);
            const auto ch = get (ev, "choices")[0];
            if (const auto t = get (get (ch, "delta"), "content"); t.isString())
            {
                r.text << t.toString();
                onText (r.text);
            }
            if (js::truthy (get (ch, "finish_reason")))
                finish = get (ch, "finish_reason").toString();
            return true;
        });
        if (h.status >= 300)
            failFor (h);
        r.truncated = finish == "length";
        if (r.text.trim().isEmpty())
            throw ProviderError { "empty", {} };
        return r;
    }

private:
    juce::String base() const { return (cfg.baseUrl.isNotEmpty() ? cfg.baseUrl : juce::String ("http://localhost:11434/v1")).trimCharactersAtEnd ("/"); }
    juce::String modelName()
    {
        if (cfg.model.isNotEmpty())
            return cfg.model;
        // the first model the server offers
        if (picked.isEmpty())
        {
            const auto list = fetchJson (base() + "/models", cfg.key.isNotEmpty() ? "Authorization: Bearer " + cfg.key + "\r\n" : juce::String());
            picked = js::get (js::get (list, "data")[0], "id").toString();
            if (picked.isEmpty())
                throw ProviderError { "model", "no models are installed on the local server" };
        }
        return picked;
    }
    ProviderConfig cfg;
    juce::String picked;
};
} // namespace

// --------------------------------------------------------------------------------------------
Provider::Http Provider::post (const juce::String& url, const juce::String& headers, const juce::String& json, bool sse, const std::function<bool (const juce::String&)>& onLine)
{
    cancelled = false;
    // the address exactly as given (a query such as ?alt=sse stays in it, not in the body)
    juce::WebInputStream s (juce::URL::createWithoutParsing (url).withPOSTData (json), true);
    s.withExtraHeaders (headers).withConnectionTimeout (timeoutMs);
    {
        const juce::ScopedLock sl (lock);
        current = &s;
    }
    struct Clear
    {
        Provider& p;
        ~Clear()
        {
            const juce::ScopedLock sl (p.lock);
            p.current = nullptr;
        }
    } clear { *this };
    const bool ok = s.connect (nullptr);
    if (cancelled)
        throw ProviderError { "cancelled", {} };
    if (! ok)
        throw ProviderError { "network", {} };
    Http h;
    h.status = s.getStatusCode();
    if (h.status >= 300)
    {
        h.errorBody = s.readEntireStreamAsString();
        return h;
    }
    while (! s.isExhausted())
    {
        const auto line = s.readNextLine();
        if (cancelled)
            throw ProviderError { "cancelled", {} };
        if (sse)
        {
            if (! line.startsWith ("data:"))
                continue;
            if (! onLine (line.substring (5).trimStart()))
                break;
        }
        else if (! onLine (line))
            break;
    }
    if (cancelled)
        throw ProviderError { "cancelled", {} };
    return h;
}

juce::var Provider::fetchJson (const juce::String& url, const juce::String& headers)
{
    juce::WebInputStream s (juce::URL::createWithoutParsing (url), false);
    s.withExtraHeaders (headers).withConnectionTimeout (timeoutMs);
    if (! s.connect (nullptr))
        throw ProviderError { "network", {} };
    Http h;
    h.status = s.getStatusCode();
    const auto text = s.readEntireStreamAsString();
    if (h.status >= 300)
    {
        h.errorBody = text;
        failFor (h);
    }
    return juce::JSON::parse (text);
}

void Provider::failFor (const Http& h) const
{
    // the provider's message: Anthropic {error: {type, message}}, Google {error: {code, message, status}}, OpenAI-style {error: {message}} or {error: "..."}
    const auto v = juce::JSON::parse (h.errorBody);
    const auto e = js::get (v, "error");
    auto detail = e.isString() ? e.toString() : js::get (e, "message").toString();
    if (detail.isEmpty())
        detail = h.errorBody.substring (0, 300);
    const auto type = js::get (e, "type").toString() + js::get (e, "status").toString();
    juce::String code = "http";
    if (h.status == 401 || h.status == 403 || type.contains ("authentication") || type.contains ("PERMISSION_DENIED") || type.contains ("UNAUTHENTICATED")
        || detail.containsIgnoreCase ("API key not valid"))
        code = "auth";
    else if (h.status == 429 || type.contains ("RESOURCE_EXHAUSTED"))
        code = "rate_limited";
    else if (h.status == 529 || (h.status >= 500 && h.status <= 504) || type.contains ("overloaded") || type.contains ("UNAVAILABLE"))
        code = "overloaded";
    else if (h.status == 413 || detail.containsIgnoreCase ("too long") || detail.containsIgnoreCase ("exceeds the maximum") || detail.containsIgnoreCase ("context length"))
        code = "too_large";
    else if (h.status == 404)
        code = "model";
    throw ProviderError { code, detail };
}

juce::String Provider::test()
{
    try
    {
        send ({ { "user", "You check a connection." }, { "user", "Reply with the word OK." } }, { false, "quick" }, [] (const juce::String&) {});
        return {};
    }
    catch (const ProviderError& e)
    {
        return errorText (e, name());
    }
}

void Provider::cancel()
{
    cancelled = true;
    const juce::ScopedLock sl (lock);
    if (current != nullptr)
        current->cancel();
}

std::unique_ptr<Provider> makeProvider (const ProviderConfig& c)
{
    if (c.kind == "claude")
        return std::make_unique<Claude> (c);
    if (c.kind == "gemini")
        return std::make_unique<Gemini> (c);
    if (c.kind == "local")
        return std::make_unique<Local> (c);
    return nullptr;
}

juce::String defaultModel (const juce::String& kind, const juce::String& tier)
{
    if (kind == "claude")
        return tier == "quick" ? "claude-haiku-5-5" : "claude-sonnet-5-5";
    if (kind == "gemini")
        return "gemini-flash-latest";
    return {};
}

juce::String errorText (const ProviderError& e, const juce::String& p)
{
    if (e.code == "auth")
        return p + " didn't accept the API key. Check it in Settings, Assistant.";
    if (e.code == "rate_limited")
        return "You have reached a usage limit at " + p + " for now. Try again in a little while.";
    if (e.code == "overloaded")
        return p + " is busy right now. Try again in a moment.";
    if (e.code == "too_large")
        return "This project is too big to send in one go. Try a smaller question.";
    if (e.code == "refused")
        return p + " declined that one. Try asking in a different way.";
    if (e.code == "empty")
        return "No answer came back. Try asking for less at once.";
    if (e.code == "cancelled")
        return "Stopped.";
    if (e.code == "network")
        return p == "Local model" ? "Couldn't reach the local model. Is its server running, and is the address in Settings, Assistant right?"
                                  : "Couldn't reach " + p + ". Check the internet connection and try again.";
    if (e.code == "model")
        return p + " doesn't know that model" + (e.detail.isNotEmpty() ? " (" + e.detail + ")" : juce::String()) + ". Check the model in Settings, Assistant.";
    return "Something went wrong reaching " + p + (e.detail.isNotEmpty() ? ": " + e.detail : juce::String (". Try again."));
}
} // namespace bb::assistant
