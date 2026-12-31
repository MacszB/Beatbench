#include "assistant/HelperVocals.h"

#include "assistant/HelperWords.h"
#include "model/JsValue.h"
#include "vocals/AiVocal.h"
#include "vocals/OtherLanguages.h"

namespace bb::assistant
{
using words::match;

static bool has (const juce::String& t, const wchar_t* re) { return ! match (t, re).isEmpty(); }

std::optional<LocalReply> vocalWords (const juce::String& q)
{
    auto raw = q.trim().replaceCharacters (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x99\xe2\x80\x98\xe2\x80\x9c\xe2\x80\x9d")), "''\"\"");
    for (bool again = true; again;)
    {
        again = false;
        for (auto* polite : { "please ", "hey ", "now ", "ok ", "okay ", "can you ", "could you ", "would you ", "just ", "i want you to ", "i'd like you to ", "let's ", "then ", "also ", "and " })
            if (raw.startsWithIgnoreCase (polite))
            {
                raw = raw.substring (juce::String (polite).length()).trimStart();
                again = true;
            }
    }
    if (has (q.toLowerCase(), L"\\blet'?s say\\b")) // ("let's say 100 BPM")
        return std::nullopt;
    const auto lower = raw.toLowerCase().trimCharactersAtEnd (".!? ");
    const auto open = [] (const juce::String& say) { return LocalReply { say, { js::obj ({ { "do", "aiVocal" } }) } }; };
    const juce::String how = "Type a word or a sentence in the window I opened, pick a voice and press Make it. It lands in My sounds, under AI vocals. Or tell me here: say \"make a vocal that says lose control\".";

    // the window itself, or how it's done
    if (has (lower, L"^(?:(?:open|show|start|use|launch|go to|where(?:'s| is| are)|what(?:'s| is| are)|how (?:do|can) i (?:use|open|find)|make|create|add|generate|i want|i need|give me)\\s+)?(?:(?:the|an?|some|me|my)\\s+)*(?:ai|a\\.i\\.|artificial|computer|generated) (?:vocals?|voices?|singers?|vox)(?: (?:studio|window|maker|generator|tool|sounds?))?$")
        || has (lower, L"^(?:open |show |use )?(?:the )?text.to.(?:speech|vocals?|voice)(?: \\w+)?$")
        || has (lower, L"^(?:how|where) (?:do|can|could|would) (?:i|you|we) .*\\b(?:ai (?:vocals?|voices?)|(?:type|write) (?:the |some |my )?(?:words|lyrics|text)|text.to.speech|(?:vocals?|voice) (?:that )?(?:say|says|sings?) (?:something|words|what|my))\\b"))
        return open (how);
    if (has (lower, L"^(?:how|what|why|when|where|which|who|is|are|do|does|did|should|will|tell me|explain|don'?t|stop)\\b"))
        return std::nullopt;

    // the words, and what is said about the voice around them
    juce::String text, about;
    static constexpr auto voiceWord = L"(?:vocals?|vox|voices?|singers?|voice.?overs?|acapp?ella|ad.?libs?|tag|producer tag|chant|robot|demon|choir|rapper|(?:wo)?m[ae]n|girls?|boys?|guys?|lady|female|male|someone|somebody|vocal (?:sample|sound|chop|line|phrase|hook|one.?shot))";
    static const auto asking = std::wstring (L"^((?:make|create|add|put|give me|generate|record|i want|i need|i'd like|do|get|have|let|build|drop|throw in|insert)\\b(?:(?!\\b(?:says?|saying|sings?|singing|chants?|chanting)\\b).){0,60}?\\b") + voiceWord + L"\\b(?:(?!\\b(?:says?|saying|sings?|singing|chants?|chanting)\\b).){0,40}?)\\s*\\b(?:that |who |which |to |just )*(?:says?|saying|sings?|singing|whispers?|whispering|shouts?|shouting|chants?|chanting|with the (?:words?|lyrics?|text|phrase))\\s*[:,]?\\s+(.+)$";
    const auto m = match (raw, asking.c_str());
    juce::String verb;
    if (! m.isEmpty())
    {
        about = m[1];
        verb = raw.substring (m[1].length(), raw.length() - m[2].length()).toLowerCase();
        text = m[2];
    }
    else if (const auto s = match (raw, L"^(say|sing|whisper|shout|chant)\\s*[:,]?\\s+(.+)$"); ! s.isEmpty())
    {
        verb = s[1].toLowerCase();
        text = s[2];
        // (a chat or a setting, not a vocal)
        const bool voiced = text.containsChar ('"') || has (text.toLowerCase(), L"\\b(?:in|with|as|using) an? .*\\b(?:voice|accent|robot|demon|whisper)\\b");
        if (! voiced && has (text.toLowerCase(), L"\\b\\d+ ?(?:bpm|bars?|steps?|percent|db|semitones?)\\b|\\d ?%|\\b[a-g](?: sharp| flat|#|b)? (?:major|minor)\\b"))
            return std::nullopt;
        if (! voiced && has (text.toLowerCase(), L"^(?:something|anything|nothing|hi|hello|hey|that|it|this|what|when|who|how|why|if|again|sorry|thanks|thank you|please|yes|no|me|to|your|you|a joke|more|less|along|along with .*|better|higher|lower|the same)\\b[^\"]*$"))
            return std::nullopt;
    }
    else
        return std::nullopt;

    // in quotes: exactly that. Otherwise what comes after the words is taken off their end.
    if (const auto c = match (text, L"^(.*?)\"([^\"]+)\"?(.*)$"); ! c.isEmpty())
    {
        about << " " << c[1] << " " << c[3];
        text = c[2];
    }
    else if (const auto a = match (text, L"^()'(.+)'(?![a-z])(.*)$"); ! a.isEmpty())
    {
        about << " " << a[3];
        text = a[2];
    }
    else
    {
        // ("dance to the beat" can be the words themselves: only cut off when it is to be put somewhere)
        const bool putting = has (about.toLowerCase(), L"^(?:add|put|drop|throw in|insert)\\b");
        for (bool more = true; more;)
        {
            more = false;
            for (auto* tail : { L"^(.+?)[,;]?\\s+((?:in|with|using) (?:an?|the|my|some) [\\w' -]{0,40}?\\b(?:voice|accent|tone|effect|singer|autotune|auto-tune|robot|demon|whisper|harmony|harmonies|stutter)s?)[.!]*$",
                                L"^(.+?)[,;]?\\s+((?:in|by|with|using) (?:heart|bella|nova|aoede|kore|sarah|nicole|emma|isabella|michael|puck|fenrir|onyx|echo|george|fable)(?:'s voice)?)[.!]*$",
                                L"^(.+?)[,;]?\\s+(in (?:the )?key|on (?:one|a single) note|(?:auto.?tuned|sung|whispered|robotic|like a (?:robot|demon|chipmunk|whisper|phone ?call|choir)|as a (?:robot|demon|whisper|chipmunk)))[.!]*$",
                                putting ? L"^(.+?)[,;]?\\s+((?:in|into|to|on|onto|over|for) (?:the|my|this) (?:beat|song|track|rack|channel rack|project|playlist))[.!]*$"
                                        : L"^(.+?)[,;]?\\s+(for (?:the|my|this) (?:beat|song|track|project))[.!]*$",
                                L"^(.+?)[,;]?\\s+(and (?:then )?(?:add|put|save|play) (?:it|that|this)(?: (?:in|into|to|on) (?:the|my) [\\w ]{1,20})?)[.!]*$",
                                L"^(.+?)[,;]?\\s+(please|for me)[.!]*$" })
                if (const auto c2 = match (text, tail); ! c2.isEmpty())
                {
                    about << " " << c2[2];
                    text = c2[1];
                    more = true;
                }
        }
    }
    text = text.trim().substring (0, 200);
    bool letters = text.containsAnyOf ("0123456789");
    for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c)
        letters = letters || voice::OtherLanguages::isLetter (*c);
    if (! letters)
        return std::nullopt;
    if (has (text.toLowerCase(), L"^(?:something|anything|some ?words?|words|lyrics|stuff|what(?:ever)? i (?:want|type|write|say).*|my (?:words|lyrics|text).*)$"))
        return open (how);

    const auto a = (about + " " + verb).toLowerCase();
    auto act = js::obj ({ { "do", "aiVocal" }, { "text", text } });
    int who = voice::singerFor (a);
    // ("by Echo", "with Heart's voice": named, though the words alone mean something else)
    if (const auto named = match (a, L"\\b(?:by|with|using) (heart|echo)\\b(?! ?(?:effect|and))"); ! named.isEmpty())
        for (size_t i = 0; i < voice::singers().size(); ++i)
            if (named[1] == voice::singers()[i].id)
                who = static_cast<int> (i);
    if (who >= 0)
        js::set (act, "voice", voice::singers()[static_cast<size_t> (who)].id);
    const auto count = juce::StringArray::fromTokens (text, " ", "").size();
    const bool sung = has (a, L"\\b(?:sing(?:s|ing|ers?)?|sung|choir|chant\\w*)\\b");
    const juce::String way = has (a, L"\\bon (?:one|a single) note\\b") ? "note" : has (a, L"\\bauto.?tun\\w*|\\bin (?:the )?key\\b") ? "tune" : has (a, L"\\b(?:tags?|voice.?overs?|spoken|speak\\w*|talk\\w*|normal(?:ly)?|narrat\\w*|announce\\w*|whisper\\w*)\\b") ? "spoken" : sung && count <= 1 ? "note" : "song";
    js::set (act, "style", way);
    const auto effect = voice::effectFor (a);
    js::set (act, "effect", voice::effects()[static_cast<size_t> (effect)].id);
    const bool add = has (a, L"^\\s*(?:add|put|drop|throw in|insert)\\b") || has (a, L"\\b(?:add|put) (?:it|that|this)\\b|\\b(?:in|into|to|on|onto|over|for) (?:the|my|this) (?:beat|song|track|rack|channel rack|project|playlist)\\b");
    js::set (act, "add", add);

    juce::String say = "I'm making a vocal that " + juce::String (sung || way == "note" || way == "tune" ? "sings" : "says") + " \"" + text + "\"";
    if (who >= 0)
        say << " with " << voice::singers()[static_cast<size_t> (who)].name << ", " << voice::singers()[static_cast<size_t> (who)].about;
    if (effect != voice::Effect::none)
        say << (who >= 0 ? " and the " : " with the ") << juce::String (voice::effects()[static_cast<size_t> (effect)].name).toLowerCase() << " effect";
    if (way == "song")
        say << ", in time with your song and on its notes";
    say << ". It goes into My sounds, under AI vocals" << (add ? ", and onto the channel rack." : ".") << " For your first one, the window asks you to download the voices.";
    return LocalReply { say, { act } };
}
} // namespace bb::assistant
