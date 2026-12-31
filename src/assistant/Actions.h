#pragma once

#include "model/ProjectState.h"

#include <functional>
#include <optional>

namespace bb::model
{
class SoundLibrary;
}

// The assistant's actions on the project (assistant.js run): every provider and the built-in helper
// return the same list, and this carries it out. All the changes of one reply are one undo step, and
// the state before them is kept for the reply's own Undo button.
namespace bb::assistant
{
// what the app does for actions that aren't project data
struct Hooks
{
    std::function<void (const juce::String& window)> openWindow; // rack roll list mix voc sc smp
    std::function<void()> showBrowser, openExport, play, stop, modeChanged;
    std::function<void (bool)> setMetronome;
    std::function<void (const juce::String& what)> hear;   // a song to learn from: "listen", "stop" or "file"
    std::function<void (const juce::String& genre)> lesson; // the tutorial (Lesson.h): a genre, "", "continue" or "stop"
    std::function<void (const juce::String& set, const juce::String& search)> plugins; // the free plug-ins window, at a set of picks or a search
    std::function<void (const juce::var& ask)> finish; // balance and master the song: {balance, master, loud: "streaming"|"loud"|"very", like: "song", off}
    std::function<void (const juce::var& ask)> aiVocal; // typed words as a vocal: {text, voice, style: "song"|"spoken"|"note"|"tune", effect, add}; no text opens the window
    std::function<void (const juce::var& ask)> graph; // music from equations: {example} or {title, bars, bpm, lines: [{name, y, v, snd, vol, grit, key}]}, play
    std::function<void (const juce::String& what)> battle; // Beatbattles: "start", "import", "add" (its sounds to the rack) or "finish"
    std::function<void (bool redo)> undo; // the app's Undo or Redo, after the reply's other changes
    std::function<void (bool fresh)> runAutopilot;
    std::function<std::pair<bool, juce::String>()> followSong;                            // B.ascSongDepth
    std::function<void (const juce::String& channelId, const juce::String& soundId)> bounceInto; // a built-in sound sampled onto a channel
    std::function<std::optional<std::pair<int, bool>> (const juce::var& channel)> detectKey; // key, minor
    std::function<void (const juce::String&)> toast;
    std::function<void (juce::var& vocalTrack)> newVocal; // B.mkVocal: Settings' preset and noise cancel for a new vocal track
    juce::Array<juce::var> userAscPresets, userVocPresets;
    const model::SoundLibrary* library = nullptr;
};

struct Result
{
    juce::StringArray done, errors;
    juce::Array<juce::var> guide;   // tour steps {target, text}
    juce::String before;            // the project before the changes (empty: nothing changed)
    std::vector<std::pair<int, juce::String>> made; // which action made a channel or pattern, and its id (an action's "as" sets it)
    juce::String openVoc, openSmp;  // a channel to show in the vocal studio or the sampler
};

Result run (model::ProjectState& state, const juce::Array<juce::var>& actions, Hooks& hooks);
} // namespace bb::assistant
