#include "assistant/HelperGraph.h"

#include "assistant/HelperWords.h"
#include "model/JsValue.h"

namespace bb::assistant
{
static bool has (const juce::String& t, const wchar_t* re) { return ! words::match (t, re).isEmpty(); }

std::optional<LocalReply> graphWords (const juce::String& q)
{
    const auto t = q.toLowerCase().trim();
    const bool math = has (t, L"\\b(?:math(?!.?(?:rock|metal|core|pop)\\b)|maths|mathematics|mathematical|equations?|formulas?|desmos)\\b");
    const bool graph = has (t, L"\\bgraphs?\\b") && ! has (t, L"\\b(?:pitch|eq|sidechain|volume|automation|velocity|curve) graph|\\bgraph of\\b");
    if (! math && ! graph)
        return std::nullopt;
    if (has (t, L"\\b(?:make|create|build|write|generate|give me|do|compose|produce|play|show me)\\b") && has (t, L"\\b(?:beat|song|music|track|loop|melody|drop|tune|something|hardtekk|tekk|phonk|house|trap)\\b"))
    {
        const char* example = has (t, L"\\bphonk\\b") ? "Phonk"
                              : has (t, L"\\b(?:house|disco|garage|dance)\\b") ? "House"
                              : has (t, L"\\b(?:trap|drill|rap|hip.?hop|808s?)\\b") ? "Trap"
                              : has (t, L"\\b(?:chip.?tune|8.?bit|video.?game|game|console|arcade|retro)\\b") ? "Game console"
                              : has (t, L"\\b(?:ambient|calm|chill|slow|lo.?fi|relax\\w*|soft)\\b") ? "Slow waves"
                                                                                                : "Hardtekk";
        return LocalReply { "Here is a " + juce::String (example).toLowerCase() + " beat where every sound is one equation, playing in the Graph window (F4). Press Build up to hear the lines come in one by one, change any number while it plays, and press Add all to the beat to use it in your song.",
                            { js::obj ({ { "do", "graph" }, { "example", example }, { "play", true } }) } };
    }
    if (has (t, L"^(?:please |can you |could you )?(?:open|show|bring up|go to|switch to|launch|pull up|where(?:'s| is))\\b") || has (t, L"^(?:the )?(?:musical |math |music )?graph(?: window| section)?$"))
        return LocalReply { "Here is the Graph (F4): every line is an equation, and its curve is the sound. Pick one of the Examples to start.", { js::obj ({ { "do", "open" }, { "window", "graph" } }) } };
    return std::nullopt;
}
} // namespace bb::assistant
