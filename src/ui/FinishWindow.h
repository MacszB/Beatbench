#pragma once

#include "mix/Finish.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// "Finish the song": listens to the song and balances and masters it (mix/Finish), shows what changed and lets you
// compare before and after. Everything is one undo step.
namespace bb::ui
{
struct FinishHost
{
    model::ProjectState* state = nullptr;
    std::function<std::pair<std::shared_ptr<const engine::PluginVoices>, std::shared_ptr<const engine::FxChains>> (double rate)> renderPlugins;
    std::function<void (const juce::var& project)> prepare; // on the worker: what a render needs ready
    std::optional<mix::Sound> heard;                        // the last song the assistant listened to
    juce::String heardName;
};
struct FinishAsk
{
    bool start = false, balance = true, master = true, likeHeard = false;
    double lufs = 0;    // 0: as chosen in the window
    juce::File song;    // sound like this file
};
juce::Component* showFinish (juce::Component* parent, const FinishHost& host, const FinishAsk& ask = {});
bool finishBusy();      // for the self-test
} // namespace bb::ui
