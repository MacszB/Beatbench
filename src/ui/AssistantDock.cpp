#include "ui/AssistantDock.h"

#include "assistant/Helper.h"
#include "assistant/HelperVocals.h"
#include "io/AudioImport.h"
#include "model/JsValue.h"
#include "platform/Loopback.h"

namespace bb::ui
{
namespace
{
const juce::Colour mint (0xff5fd6bd), errCol (0xffff8a8a);
} // namespace

// assistant.js md: **bold**, `code`, lists and paragraphs
juce::AttributedString markdown (const juce::String& text, juce::Colour ink, float size)
{
    juce::AttributedString a;
    a.setWordWrap (juce::AttributedString::byWord);
    a.setLineSpacing (3.0f);
    const auto regular = font (Face::interRegular, size), bold = font (Face::interSemiBold, size), code = font (Face::interMedium, size - 1);
    const auto inlineText = [&] (const juce::String& s)
    {
        bool b = false, c = false;
        juce::String run;
        const auto flush = [&]
        {
            if (run.isNotEmpty())
                a.append (run, c ? code : b ? bold : regular, c ? mint : ink);
            run.clear();
        };
        for (int i = 0; i < s.length(); ++i)
        {
            if (! c && s.substring (i, i + 2) == "**")
            {
                flush();
                b = ! b;
                ++i;
            }
            else if (s[i] == '`')
            {
                flush();
                c = ! c;
            }
            else
                run << s[i];
        }
        flush();
    };
    const auto lines = juce::StringArray::fromLines (text);
    bool first = true, blank = false;
    for (auto& l : lines)
    {
        const auto t = l.trim();
        if (t.isEmpty())
        {
            blank = true;
            continue;
        }
        if (! first)
            a.append (blank ? "\n\n" : "\n", regular, ink);
        first = blank = false;
        if (t.startsWith ("- ") || t.startsWith ("* ") || t.startsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2 "))))
        {
            a.append (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2  ")), regular, mint);
            inlineText (t.fromFirstOccurrenceOf (" ", false, false).trimStart());
        }
        else
            inlineText (t);
    }
    return a;
}

namespace
{
const juce::StringArray suggestions { juce::String ("Teach me to make a beat"), juce::String ("Beat inspired by Daft Punk"), juce::String (juce::CharPointer_UTF8 ("What makes Kaytranada\xe2\x80\x99s drums bounce?")),
                                      juce::String ("Make a trap beat"), juce::String ("Chords in A minor"), juce::String ("Write a bass line for my chords"),
                                      juce::String ("Where do I change the tempo?"), juce::String ("Show me around") };
} // namespace

// one message: the words, then (for the assistant) what it changed with Undo, a note and sources
class AssistantDock::Bubble final : public juce::Component
{
public:
    explicit Bubble (bool u) : user (u)
    {
        undo.setButtonText ("Undo these changes");
        undo.setTooltip ("Put the project back the way it was before this reply");
        addChildComponent (undo);
    }
    bool user;
    juce::String text, note, before;
    juce::StringArray done, errors;
    bool undone = false, waiting = false;
    juce::TextButton undo;
    juce::OwnedArray<juce::HyperlinkButton> links;
    juce::OwnedArray<juce::TextButton> next; // what to do with it: one click

    void offer (const juce::String& label, const juce::String& tip, std::function<void()> go)
    {
        auto* b = next.add (new juce::TextButton (label));
        b->setTooltip (tip);
        b->onClick = std::move (go);
        addAndMakeVisible (b);
    }

    void setSources (const juce::Array<juce::var>& src)
    {
        links.clear();
        juce::StringArray seen;
        for (auto& s : src)
        {
            const auto url = js::get (s, "url").toString();
            if (! url.startsWithIgnoreCase ("http") || seen.contains (url) || links.size() >= 6)
                continue;
            seen.add (url);
            auto title = js::get (s, "title").toString();
            if (title.isEmpty())
                title = juce::URL (url).getDomain().replace ("www.", "");
            auto* l = links.add (new juce::HyperlinkButton (title.substring (0, 40), juce::URL (url)));
            l->setFont (font (Face::interRegular, 12), false, juce::Justification::centredLeft);
            l->setColour (juce::HyperlinkButton::textColourId, mint);
            l->setTooltip (url);
            addAndMakeVisible (l);
        }
    }

    juce::TextLayout layoutFor (int w) const
    {
        juce::TextLayout l;
        l.createLayout (markdown (waiting && text.isEmpty() ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")) : text, user ? colours::ink : colours::ink), static_cast<float> (w));
        return l;
    }
    juce::TextLayout smallLayout (const juce::String& s, juce::Colour c, int w) const
    {
        juce::AttributedString a;
        a.setWordWrap (juce::AttributedString::byWord);
        a.append (s, font (Face::interRegular, 13), c);
        juce::TextLayout l;
        l.createLayout (a, static_cast<float> (w));
        return l;
    }
    juce::String appliedText() const
    {
        juce::String s;
        for (auto& d : done)
            s << juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2 ")) << d << "\n";
        return s.trimEnd();
    }
    int textWidth (int w) const { return user ? w - 60 : w - 8; }
    int heightFor (int w)
    {
        int h = static_cast<int> (layoutFor (textWidth (w) - 20).getHeight()) + 16;
        if (note.isNotEmpty())
            h += static_cast<int> (smallLayout (note, errCol, w - 8).getHeight()) + 8;
        if (! done.isEmpty() || ! errors.isEmpty())
        {
            h += 10;
            if (! done.isEmpty())
                h += static_cast<int> (smallLayout (appliedText(), colours::dim, w - 28).getHeight()) + 6;
            if (! errors.isEmpty())
                h += static_cast<int> (smallLayout ("Skipped: " + errors.joinIntoString ("; "), errCol, w - 28).getHeight()) + 6;
            if (before.isNotEmpty())
                h += 34;
            h += 8;
        }
        h += 34 * next.size();
        if (! links.isEmpty())
            h += 22 + 20 * links.size();
        return h;
    }
    void paint (juce::Graphics& g) override
    {
        const int w = getWidth();
        const int tw = textWidth (w);
        auto l = layoutFor (tw - 20);
        const float th = l.getHeight();
        juce::Rectangle<float> box (user ? static_cast<float> (w - tw) : 0.0f, 0.0f, static_cast<float> (tw), th + 16);
        g.setColour (user ? colours::bg3 : colours::bg2.withAlpha (.0f));
        if (user)
            g.fillRoundedRectangle (box, 10);
        l.draw (g, box.reduced (10, 8).withHeight (th));
        float y = box.getBottom();
        if (note.isNotEmpty())
        {
            auto n = smallLayout (note, errCol, w - 8);
            n.draw (g, { 4, y + 4, static_cast<float> (w - 8), n.getHeight() });
            y += n.getHeight() + 8;
        }
        if (! done.isEmpty() || ! errors.isEmpty())
        {
            const float top = y + 6;
            y += 14;
            if (! done.isEmpty())
            {
                auto d = smallLayout (appliedText(), colours::dim, w - 28);
                d.draw (g, { 14, y, static_cast<float> (w - 28), d.getHeight() });
                y += d.getHeight() + 6;
            }
            if (! errors.isEmpty())
            {
                auto e = smallLayout ("Skipped: " + errors.joinIntoString ("; "), errCol, w - 28);
                e.draw (g, { 14, y, static_cast<float> (w - 28), e.getHeight() });
                y += e.getHeight() + 6;
            }
            if (before.isNotEmpty())
                y += 34;
            g.setColour (mint.withAlpha (.5f));
            g.drawRoundedRectangle ({ 2, top, static_cast<float> (w - 4), y - top + 2 }, 8, 1);
            y += 8;
        }
        y += static_cast<float> (34 * next.size());
        if (! links.isEmpty())
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interMedium, 12));
            g.drawText ("Sources", 4, static_cast<int> (y) + 2, 100, 18, juce::Justification::centredLeft, false);
        }
    }
    void resized() override
    {
        const int w = getWidth();
        int y = static_cast<int> (layoutFor (textWidth (w) - 20).getHeight()) + 16;
        if (note.isNotEmpty())
            y += static_cast<int> (smallLayout (note, errCol, w - 8).getHeight()) + 8;
        if (! done.isEmpty() || ! errors.isEmpty())
        {
            y += 14;
            if (! done.isEmpty())
                y += static_cast<int> (smallLayout (appliedText(), colours::dim, w - 28).getHeight()) + 6;
            if (! errors.isEmpty())
                y += static_cast<int> (smallLayout ("Skipped: " + errors.joinIntoString ("; "), errCol, w - 28).getHeight()) + 6;
            undo.setVisible (before.isNotEmpty());
            if (before.isNotEmpty())
                undo.setBounds (12, y, 170, 26);
            y += before.isNotEmpty() ? 34 : 0;
            y += 8;
        }
        for (auto* b : next)
        {
            b->setBounds (10, y + 2, std::min (w - 20, 230), 28);
            y += 34;
        }
        y += 22;
        for (auto* l : links)
        {
            l->setBounds (4, y, w - 8, 18);
            y += 20;
        }
    }
};

AssistantDock::AssistantDock (model::ProjectState& st) : state (st)
{
    clearButton.setTooltip ("Start a fresh conversation");
    clearButton.onClick = [this] { clear(); };
    closeButton.setTooltip ("Close assistant");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    sendButton.onClick = [this]
    {
        if (busy)
            stop();
        else
            send (input.getText());
    };
    research.setTooltip ("Web research: looks up artists and songs you mention (auto), for every message (always), or never (off)");
    research.onClick = [this]
    {
        const juce::StringArray o { "auto", "always", "off" };
        const auto cur = setting ? setting ("research").toString() : juce::String();
        const auto next = o[(std::max (0, o.indexOf (cur.isEmpty() ? "auto" : cur)) + 1) % 3];
        if (setSetting)
            setSetting ("research", next);
        refreshMode();
    };
    songButton.setTooltip ("Learn from a song: pick an MP3, M4A, MP4, WAV, FLAC or Ogg file, or drop one on this panel. It stays on this computer.");
    songButton.onClick = [this] { if (pickSong) pickSong(); };
    listenButton.setTooltip ("Learn from a song that's playing in your browser or music app: about 20 seconds, and you can keep working. Nothing is saved or sent.");
    listenButton.onClick = [this]
    {
        if (hearing)
            stopListening();
        else
            listen();
    };
    input.setMultiLine (true, true);
    input.setReturnKeyStartsNewLine (false);
    input.onTextChange = [this] { if (! input.isEmpty() && offlineOn()) offline->wake (graphicsCard()); }; // (ready by the time it is sent)
    input.onReturnKey = [this] { if (! busy) send (input.getText()); };
    input.setTextToShowWhenEmpty (juce::CharPointer_UTF8 ("Ask anything, like \xe2\x80\x9cwhere is the mixer?\xe2\x80\x9d or \xe2\x80\x9cmake a trap beat\xe2\x80\x9d"), colours::dim);
    input.setFont (font (Face::interRegular, 14));
    input.setTitle ("Message the assistant");
    for (auto& s : suggestions)
    {
        auto* b = chips.add (new juce::TextButton (s));
        b->onClick = [this, s] { send (s); };
        addAndMakeVisible (b);
    }
    view.setViewedComponent (&list, false);
    view.setScrollBarsShown (true, false);
    for (auto* c : std::initializer_list<juce::Component*> { &clearButton, &closeButton, &sendButton, &input, &view, &research, &songButton, &listenButton })
        addAndMakeVisible (c);
    greet();
    startTimerHz (15);
}

AssistantDock::~AssistantDock()
{
    *alive = false;
    stopTimer();
    if (provider != nullptr)
        provider->cancel();
    if (askingOffline)
        offline->ai.cancel();
    stopHearing = true;
    if (worker.joinable())
        worker.join();
    if (listener.joinable())
        listener.join();
}

void AssistantDock::greet()
{
    add (false, "Hi! I can show you where things are, explain how something works, or make ideas for you: beats, chords, bass lines, melodies and arrangements. Anything I change can be undone with one click.");
}

AssistantDock::Bubble& AssistantDock::add (bool user, const juce::String& text)
{
    auto* b = bubbles.add (new Bubble (user));
    b->text = text;
    b->undo.onClick = [this, b]
    {
        if (b->before.isEmpty() || b->undone)
            return;
        state.restore (b->before);
        b->undone = true;
        b->undo.setEnabled (false);
        b->undo.setButtonText ("Undone");
        if (toast)
            toast ("Assistant changes undone");
    };
    list.addAndMakeVisible (b);
    scrollDown = true;
    layoutMessages();
    return *b;
}

void AssistantDock::layoutMessages()
{
    const int w = std::max (100, view.getMaximumVisibleWidth() - 4);
    int y = 8;
    for (auto* b : bubbles)
    {
        const int h = b->heightFor (w);
        b->setBounds (0, y, w, h);
        b->resized();
        b->repaint();
        y += h + 12;
    }
    list.setSize (w, y);
    if (scrollDown)
    {
        view.setViewPosition (0, std::max (0, y - view.getHeight()));
        scrollDown = false;
    }
}

void AssistantDock::refreshMode()
{
    const auto name = providerName ? providerName() : juce::String();
    mode = name.isEmpty() ? juce::String ("Built-in helper") : name;
    if (offlineOn())
        mode = "Offline AI";
    footer = offlineOn() ? juce::String ("The offline AI runs on this computer: nothing you write leaves it. It can be wrong.") : name.isEmpty() ? juce::String ("The built-in helper answers. Settings, Assistant has a free offline AI that understands much more.")
                            : "Your messages and a summary of this project go to " + name + ".";
    const auto r = setting ? setting ("research").toString() : juce::String();
    research.setButtonText ("Research: " + (r.isEmpty() ? juce::String ("auto") : r));
    research.setVisible (name == "Claude" || name == "Gemini");
    const bool showChips = ! setting || setting ("chips").isVoid() || static_cast<bool> (setting ("chips"));
    for (auto* c : chips)
        c->setVisible (showChips && topSpace == 0);
    resized();
    repaint();
}

void AssistantDock::send (const juce::String& raw)
{
    const auto text = raw.trim();
    if (text.isEmpty() || busy)
        return;
    add (true, text);
    hist.push_back ({ "user", text });
    input.clear();
    auto& b = add (false, {});
    b.waiting = true;
    // (a song to listen to, or a link to one, is for the app itself, whoever answers otherwise; so are the free plug-ins
    // and words for a vocal when the offline AI answers, which knows nothing of them)
    const bool ours = assistant::aboutListening (text) || (offlineOn() && (assistant::aboutFreePlugins (text) || assistant::vocalWords (text)));
    if (! ours && offlineOn())
    {
        askOffline (b, text);
        return;
    }
    auto p = makeProvider && ! ours ? makeProvider() : nullptr;
    if (p == nullptr)
    {
        local (b, text, {});
        return;
    }
    // what to ask for: web research when the message names an artist or song, a quicker model for questions
    const bool cue = assistant::researchCue (text);
    auto rm = setting ? setting ("research").toString() : juce::String();
    if (rm.isEmpty())
        rm = "auto";
    const bool canSearch = p->canSearch();
    const bool doResearch = canSearch && (rm == "always" || (rm == "auto" && cue));
    const assistant::SendOptions opts { doResearch, assistant::tierFor (text, doResearch) };
    const auto conv = assistant::buildInput (text, doResearch ? "research" : cue && ! canSearch ? "memory" : "", hist,
                                             setting ? setting ("replyLen").toString() : juce::String ("normal"), state.project(), uiInfo ? uiInfo() : assistant::UiInfo {});
    if (doResearch)
        b.text = "Researching on the web...";
    busy = true;
    sendButton.setButtonText ("Stop");
    provider = std::move (p);
    {
        const juce::ScopedLock sl (lock);
        partial.clear();
        partialNew = false;
    }
    const int index = bubbles.indexOf (&b);
    const auto name = provider->name();
    if (worker.joinable())
        worker.join();
    worker = std::thread ([this, conv, opts, index, cue, canSearch, text, name, alive = alive]
    {
        assistant::ProviderReply r;
        std::optional<assistant::ProviderError> err;
        try
        {
            r = provider->send (conv, opts, [this] (const juce::String& t)
            {
                const juce::ScopedLock sl (lock);
                partial = t;
                partialNew = true;
            });
        }
        catch (const assistant::ProviderError& e)
        {
            err = e;
        }
        juce::MessageManager::callAsync ([this, r, err, index, cue, canSearch, text, name, withSearch = opts.webSearch, alive]
        {
            if (! *alive)
                return;
            if (worker.joinable())
                worker.join();
            provider.reset();
            busy = false;
            sendButton.setButtonText ("Send");
            if (index < 0 || index >= bubbles.size())
                return; // cleared meanwhile
            auto& b = *bubbles[index];
            b.waiting = false;
            if (err)
            {
                if (err->code == "cancelled")
                {
                    juce::String sofar;
                    {
                        const juce::ScopedLock sl (lock);
                        sofar = assistant::split (partial).say;
                    }
                    b.text = sofar;
                    b.note = "Stopped.";
                    if (! hist.empty())
                        hist.pop_back();
                    layoutMessages();
                    return;
                }
                // the built-in helper answers when a call fails
                local (b, text, assistant::errorText (*err, name) + " The built-in helper answered instead.");
                return;
            }
            const auto sp = assistant::split (r.text);
            const auto acts = assistant::parseActs (sp.raw);
            const auto note = r.truncated ? juce::String ("The answer was cut short. Ask for a smaller piece at a time.")
                            : withSearch && ! r.searched ? "Google's free plan has no web research, so this comes from " + name + "'s own knowledge."
                            : cue && ! canSearch ? "Web research isn't available with " + name + ", so this comes from its own knowledge." : juce::String();
            finish (b, sp.say, acts, note, withSearch ? r.sources : juce::Array<juce::var>());
            hist.push_back ({ "assistant", (sp.say.isEmpty() ? juce::String ("Done.") : sp.say) + (acts.isEmpty() ? juce::String() : juce::String ("\n(I made the changes described above.)")) });
        });
    });
}

bool AssistantDock::offlineOn() const { return setting && setting ("aiProvider").toString() == "offline" && offline->ai.installed(); }
bool AssistantDock::graphicsCard() const { return ! setting || setting ("aiOfflineCard").isVoid() || static_cast<bool> (setting ("aiOfflineCard")); }

// The offline AI says what a sentence asks for in the helper's own commands, and the helper carries them out. What the
// helper knows by itself (short commands, where things are) it answers at once.
void AssistantDock::askOffline (Bubble& b, const juce::String& text)
{
    const auto lost = [] (const assistant::LocalReply& r) { return r.actions.isEmpty() && r.say.startsWith ("I didn't understand"); };
    look();
    if (juce::StringArray::fromTokens (text, " \n\t", "").size() <= 6 || assistant::helperKnows (text, state.project()))
        if (const auto r = assistant::local (text, state.project(), random); ! lost (r))
        {
            b.waiting = false;
            finish (b, r.say, r.actions, {}, {});
            hist.push_back ({ "assistant", r.say });
            before = "they said \"" + text + "\" and this happened: " + r.say.upToFirstOccurrenceOf ("\n", false, false).substring (0, 160);
            return;
        }
    busy = askingOffline = true;
    sendButton.setButtonText ("Stop");
    if (! offline->ai.ready())
        b.text = "Waking up the offline AI. The first answer takes a little longer...";
    {
        const juce::ScopedLock sl (lock);
        partial.clear();
        partialNew = false;
    }
    const int index = bubbles.indexOf (&b);
    if (worker.joinable())
        worker.join();
    worker = std::thread ([this, text, index, was = before, card = graphicsCard(), project = js::deepCopy (state.project()), history = hist, alive = alive]
    {
        assistant::OfflineReply r;
        std::optional<assistant::ProviderError> err;
        juce::String words;
        try
        {
            offline->ai.start (card);
            r = offline->ai.understand (text, project, was);
            // a question: the helper's own answer when it has one, else the AI writes one
            if (r.commands.isEmpty())
                words = offline->ai.answer (text, project, history, [this] (const juce::String& t)
                {
                    const juce::ScopedLock sl (lock);
                    partial = t;
                    partialNew = true;
                });
        }
        catch (const assistant::ProviderError& e)
        {
            err = e;
        }
        juce::MessageManager::callAsync ([this, r, err, words, text, index, alive]
        {
            if (! *alive)
                return;
            if (worker.joinable())
                worker.join();
            busy = askingOffline = false;
            sendButton.setButtonText ("Send");
            if (index < 0 || index >= bubbles.size())
                return; // cleared meanwhile
            if (err)
            {
                offlineFailed (index, text, *err);
                return;
            }
            auto& bubble = *bubbles[index];
            bubble.waiting = false;
            if (r.commands.isEmpty())
            {
                if (words.isEmpty())
                {
                    local (bubble, text, {});
                    return;
                }
                finish (bubble, words, {}, {}, {}); // (the footer says it can be wrong)
                hist.push_back ({ "assistant", words });
                return;
            }
            juce::StringArray missed;
            const auto did = assistant::carryOut (r.commands, state.project(), random, &missed);
            if (did.actions.isEmpty())
            {
                // (it understood something the helper can't do like that: the helper's own reading, or its explanation)
                local (bubble, text, {});
                return;
            }
            finish (bubble, did.say, did.actions, missed.isEmpty() ? juce::String() : "I couldn't do this part: " + missed.joinIntoString ("; ") + ".", {});
            hist.push_back ({ "assistant", did.say });
            before = "they said \"" + text.substring (0, 200) + "\" and you did: " + r.commands.joinIntoString ("; ");
        });
    });
}

void AssistantDock::offlineFailed (int index, const juce::String& text, const assistant::ProviderError& e)
{
    auto& b = *bubbles[index];
    b.waiting = false;
    if (e.code == "cancelled")
    {
        const juce::ScopedLock sl (lock);
        b.text = partial;
        b.note = "Stopped.";
        if (! hist.empty())
            hist.pop_back();
        layoutMessages();
        return;
    }
    local (b, text, "The offline AI didn't answer (" + (e.detail.isNotEmpty() ? e.detail.upToFirstOccurrenceOf (".", false, false).substring (0, 120) : e.code) + "). The built-in helper answered instead.");
}

// what the user has in front of them, so that "make it sadder" means that
void AssistantDock::look() const
{
    if (! uiInfo)
        return;
    const auto u = uiInfo();
    assistant::lookingAt (u.frontWindow == "graph", u.graph);
}

void AssistantDock::local (Bubble& b, const juce::String& text, const juce::String& note)
{
    look();
    const auto r = assistant::local (text, state.project(), random);
    b.waiting = false;
    if (assistant::isSongLink (text) && r.actions.isEmpty())
        b.offer ("Listen", "Play the song first: I need about 20 seconds of it", [this] { listen(); });
    finish (b, r.say, r.actions, note, {});
    hist.push_back ({ "assistant", r.say });
}

void AssistantDock::hear (const juce::File& song)
{
    const auto name = song.getFileNameWithoutExtension();
    startHearing ("Listening to **" + assistant::songName (name) + "**... You can keep working.", [this, song, name] (juce::String& problem)
    {
        io::DecodedAudio a;
        if (const auto r = io::decodeAudioFile (song, a, 20 * 60); r.failed())
        {
            problem = "I couldn't read that file: " + r.getErrorMessage();
            return assistant::SongFeel();
        }
        return assistant::songFeel (a.channels, a.sampleRate, assistant::songName (name), &stopHearing);
    });
}

void AssistantDock::listen()
{
    startHearing ("I'm listening. Play the song in your browser or music app, from a part with drums if you can. You can keep working.", [this] (juce::String& problem)
    {
        const auto h = platform::hearPc (22, 40, stopHearing, [this] (double s) { heardSeconds = s; });
        heardSeconds = -1;
        if (stopHearing)
            return assistant::SongFeel();
        if (h.error.isNotEmpty())
            problem = h.error;
        else if (h.channels[0].size() < static_cast<size_t> (h.sampleRate * 8))
            problem = "I didn't hear enough. Start the song first, check that you can hear it yourself, and press Listen again. If you have the song as a file, drop it here instead.";
        return problem.isEmpty() ? assistant::songFeel (h.channels, h.sampleRate, {}, &stopHearing) : assistant::SongFeel();
    });
}

void AssistantDock::stopListening()
{
    stopHearing = true;
}

void AssistantDock::startHearing (const juce::String& say, std::function<assistant::SongFeel (juce::String& problem)> work)
{
    if (hearing)
    {
        if (toast)
            toast ("I'm still listening to the last song");
        return;
    }
    if (listener.joinable())
        listener.join();
    hearing = true;
    stopHearing = false;
    heardSeconds = -1;
    listenButton.setButtonText ("Stop");
    songButton.setEnabled (false);
    auto& b = add (false, say);
    hearingBubble = &b;
    listener = std::thread ([this, work = std::move (work), alive = alive]
    {
        juce::String problem;
        auto f = work (problem);
        juce::MessageManager::callAsync ([this, f = std::move (f), problem, alive]
        {
            if (! *alive)
                return;
            if (listener.joinable())
                listener.join();
            hearing = false;
            listenButton.setButtonText ("Listen");
            songButton.setEnabled (true);
            auto* bubble = static_cast<Bubble*> (hearingBubble.getComponent());
            if (bubble == nullptr)
                return; // cleared meanwhile
            if (stopHearing)
                bubble->text = "Stopped listening.";
            else if (problem.isNotEmpty())
                bubble->text = problem;
            else
            {
                bubble->text = assistant::heard (f);
                if (f.valid())
                {
                    // (these need no provider: the built-in helper knows the song)
                    const auto ask = [this] (const juce::String& q)
                    {
                        if (busy)
                            return;
                        add (true, q);
                        hist.push_back ({ "user", q });
                        local (add (false, {}), q, {});
                    };
                    bubble->offer ("Make a beat like it", "A new pattern with that tempo, key and feel", [ask] { ask ("make a beat like it"); });
                    bubble->offer ("Give my beat this feel", "Your notes stay; the drums, sounds, tempo and swing change", [ask] { ask ("make my beat sound like it"); });
                    bubble->offer ("Mix mine like it", "Balances and masters your song towards its tone and loudness", [ask] { ask ("mix and master my song like that song"); });
                    hist.push_back ({ "user", "(I had you listen to a song" + (f.name.isNotEmpty() ? ": " + f.name : juce::String()) + ".)" });
                    hist.push_back ({ "assistant", f.about() + (f.kick.isNotEmpty() ? "\n- Kick steps: " + f.kick : juce::String()) + (f.snare.isNotEmpty() ? "\n- Snare steps: " + f.snare : juce::String()) });
                }
            }
            scrollDown = true;
            layoutMessages();
        });
    });
}

void AssistantDock::setDropHint (bool on)
{
    if (dropHint == on)
        return;
    dropHint = on;
    repaint();
}

void AssistantDock::paintOverChildren (juce::Graphics& g)
{
    if (! dropHint)
        return;
    const auto r = getLocalBounds().toFloat().reduced (8);
    g.setColour (colours::bg1.withAlpha (.9f));
    g.fillRoundedRectangle (r, 10);
    g.setColour (mint);
    g.drawRoundedRectangle (r, 10, 2);
    g.setFont (font (Face::interSemiBold, 16));
    g.drawFittedText ("Drop a song here\nand I'll learn its feel", r.toNearestInt().reduced (20), juce::Justification::centred, 3);
}

void AssistantDock::finish (Bubble& b, const juce::String& say, const juce::Array<juce::var>& acts, const juce::String& note, const juce::Array<juce::var>& sources)
{
    b.text = say.isNotEmpty() ? say : acts.isEmpty() ? juce::String ("Hmm, I have nothing to add there.") : juce::String ("Done.");
    b.note = note;
    b.setSources (sources);
    if (! acts.isEmpty())
    {
        const auto r = assistant::run (state, acts, hooks);
        b.done = r.done;
        b.errors = r.errors;
        b.before = r.before;
        if (r.openVoc.isNotEmpty() && openVocal && r.guide.isEmpty())
            openVocal (r.openVoc);
        if (r.openSmp.isNotEmpty() && openSampler && r.guide.isEmpty())
            openSampler (r.openSmp);
        if (! r.guide.isEmpty() && startTour)
        {
            juce::Component::SafePointer<AssistantDock> self (this);
            const auto steps = r.guide;
            juce::Timer::callAfterDelay (250, [self, steps] { if (self != nullptr) self->startTour (steps); });
        }
    }
    scrollDown = true;
    layoutMessages();
}

juce::String AssistantDock::lastReply() const
{
    if (bubbles.isEmpty())
        return {};
    const auto* b = bubbles.getLast();
    return b->text + (b->done.isEmpty() ? juce::String() : "\n[done] " + b->done.joinIntoString ("; ")) + (b->errors.isEmpty() ? juce::String() : "\n[skipped] " + b->errors.joinIntoString ("; "))
         + (b->note.isEmpty() ? juce::String() : "\n[note] " + b->note);
}

void AssistantDock::pressNext (int button)
{
    if (! bubbles.isEmpty())
        if (auto* b = bubbles.getLast()->next[button]; b != nullptr && b->onClick)
            b->onClick();
}

void AssistantDock::stop()
{
    if (askingOffline)
        offline->ai.cancel();
    if (provider != nullptr)
        provider->cancel();
}

void AssistantDock::clear()
{
    assistant::forgetTalk();
    before.clear();
    stop();
    stopListening();
    hist.clear();
    list.removeAllChildren();
    bubbles.clear(); // a reply still on its way finds no bubble and is dropped
    greet();
}

void AssistantDock::timerCallback()
{
    if (hearing && heardSeconds >= 0)
        if (auto* b = static_cast<Bubble*> (hearingBubble.getComponent()))
        {
            const int s = static_cast<int> (heardSeconds.load());
            const auto t = s < 1 ? juce::String ("I'm listening, but nothing is playing yet. Start the song in your browser or music app.")
                                 : "I hear it: **" + juce::String (s) + " of 22 seconds**. Let it play; you can keep working.";
            if (t != b->text)
            {
                b->text = t;
                layoutMessages();
            }
        }
    if (! busy || bubbles.isEmpty())
        return;
    juce::String t;
    {
        const juce::ScopedLock sl (lock);
        if (! partialNew)
            return;
        partialNew = false;
        t = partial;
    }
    auto* b = bubbles.getLast();
    const auto say = assistant::split (t).say;
    if (say.isNotEmpty())
    {
        b->text = say;
        scrollDown = true;
        layoutMessages();
    }
}

void AssistantDock::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (juce::Colour (0xff111418));
    g.drawVerticalLine (0, 0, static_cast<float> (getHeight()));
    auto head = getLocalBounds().removeFromTop (50).reduced (12, 0);
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 15));
    g.drawText ("Assistant", head.withTrimmedLeft (2), juce::Justification::centredLeft, false);
    const auto chip = juce::Rectangle<float> (98, 16, static_cast<float> (juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 12), mode) + 20), 20);
    const bool live = mode != "Built-in helper";
    g.setColour (live ? mint.withAlpha (.25f) : colours::bg3);
    g.fillRoundedRectangle (chip, 10);
    g.setColour (live ? mint : colours::dim);
    g.setFont (font (Face::interMedium, 12));
    g.drawText (mode, chip, juce::Justification::centred, false);
    g.setColour (colours::line);
    g.drawHorizontalLine (50, 0, static_cast<float> (getWidth()));
    // where messages go
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 11));
    g.drawFittedText (footer, getLocalBounds().removeFromBottom (30).reduced (12, 2), juce::Justification::centredLeft, 2, 1.0f);
}

void AssistantDock::resized()
{
    auto r = getLocalBounds();
    auto head = r.removeFromTop (50).reduced (10, 12);
    closeButton.setBounds (head.removeFromRight (26));
    head.removeFromRight (6);
    clearButton.setBounds (head.removeFromRight (56));
    r.removeFromBottom (30); // the footer line
    auto bottom = r.removeFromBottom (78).reduced (12, 6);
    sendButton.setBounds (bottom.removeFromRight (64).removeFromBottom (32));
    bottom.removeFromRight (8);
    input.setBounds (bottom);
    {
        auto row = r.removeFromBottom (30).reduced (12, 2);
        listenButton.setBounds (row.removeFromRight (76));
        row.removeFromRight (6);
        songButton.setBounds (row.removeFromRight (84));
        row.removeFromRight (6);
        if (research.isVisible())
            research.setBounds (row.removeFromLeft (150));
    }
    // suggestion buttons wrap over a few rows
    if (! chips.isEmpty() && chips[0]->isVisible())
    {
        const int w = r.getWidth() - 24;
        int x = 0, rowsH = 0, y = 0;
        std::vector<juce::Rectangle<int>> places;
        for (auto* c : chips)
        {
            const int cw = std::min (w, juce::GlyphArrangement::getStringWidthInt (font (Face::interRegular, 13), c->getButtonText()) + 22);
            if (x + cw > w)
            {
                x = 0;
                y += 30;
            }
            places.push_back ({ x, y, cw, 26 });
            x += cw + 6;
            rowsH = y + 30;
        }
        auto area = r.removeFromBottom (rowsH + 6).reduced (12, 0);
        for (size_t i = 0; i < places.size(); ++i)
            chips[static_cast<int> (i)]->setBounds (places[i] + area.getPosition());
    }
    r.removeFromTop (std::min (topSpace, r.getHeight()));
    view.setBounds (r.reduced (10, 6));
    layoutMessages();
}

void AssistantDock::setTopSpace (int px)
{
    if (px == topSpace)
        return;
    topSpace = px;
    scrollDown = true;
    for (auto* c : chips) // (the suggestions make room too)
        c->setVisible (px == 0 && (! setting || setting ("chips").isVoid() || static_cast<bool> (setting ("chips"))));
    resized();
}

} // namespace bb::ui
