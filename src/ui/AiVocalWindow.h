#pragma once

#include "vocals/AiVocal.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// "AI vocals": type a word or a sentence, pick a voice, and it is said or sung. Every one lands in My sounds at once and
// is listed here to hear again, put in the beat or take away.
namespace bb::ui
{
struct AiVocalHost
{
    std::function<juce::String (const voice::Made&)> keep;     // into My sounds; its id there
    std::function<void (const juce::String& id)> remove;       // out of My sounds
    std::function<void (const juce::String& id, std::optional<int> root)> use; // onto the channel rack
    std::function<void (const juce::String& id)> play;
    std::function<void (const voice::Made&)> hear;             // a preview: heard, not kept
    std::function<void()> stop;
    std::function<bool()> isPlaying;
    std::function<void (voice::Ask&)> song;                    // fills in the song's key and tempo
};
struct AiVocalAsk
{
    juce::String text;
    int singer = -1, way = -1, effect = -1; // -1: as it is
    bool start = false, use = false;        // make it now; and put it on the rack
};
juce::Component* showAiVocal (juce::Component* parent, const AiVocalHost& host, const AiVocalAsk& ask = {});
// for the self-tests
bool aiVocalBusy();
void aiVocalSlide (double speed, double pitch); // as if moved and let go
void aiVocalPick (int singer, int way, int effect); // as if clicked (-1: not)
} // namespace bb::ui
