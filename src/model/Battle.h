#pragma once

#include "model/SoundLibrary.h"

#include <juce_core/juce_core.h>

// Beatbattles: the sounds handed out for one battle (beat-battle.net and the like). They sit in a list
// of their own, beside My sounds, and leave it when the battle is finished. Their audio lies in the
// SampleStore as any sample's does, so channels play them; what a battle brought and nothing uses any
// more is deleted at the next start (leftovers), so Undo and the song that was made keep working.
namespace bb::model
{
class Battle
{
public:
    void load (juce::File folder); // battle.json (is one on, what it brought) and sounds.json (the list)

    bool isOn() const noexcept { return started > 0; }
    juce::int64 startedAt() const noexcept { return started; } // ms; 0 when none is on
    SoundLibrary& sounds() noexcept { return list; }
    const SoundLibrary& sounds() const noexcept { return list; }
    std::function<void()> onChange; // the list or the battle changed

    void start();
    int finish(); // the list is emptied; returns how many sounds were in it
    bool undoFinish();

    // a file of the kit that was taken in from Downloads (never twice)
    bool taken (const juce::String& fileKey) const { return seen.contains (fileKey); }
    void take (const juce::String& fileKey);
    // a sample the battle brought that was not on this PC before
    void brought (const juce::String& sid);
    // brought by battles that are over: `inUse` says which are still needed (they are asked about again
    // next time); the others are returned, to be deleted, and forgotten
    juce::StringArray leftovers (const std::function<bool (const juce::String& sid)>& inUse);

private:
    void save() const;
    void changed();
    juce::File file;
    SoundLibrary list;
    juce::int64 started = 0;
    juce::StringArray seen, sids;
    struct Last { juce::int64 started = 0; juce::StringArray seen; juce::var list; } last; // for undoFinish
};
} // namespace bb::model
