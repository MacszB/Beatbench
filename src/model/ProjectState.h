#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

// The open project (the web app's B.S) and its undo history (core.js B.commit, B.c1,
// B.endGesture, B.undo, B.redo, B.restore): snapshots of the project as JSON text. A gesture (a
// knob drag, a paint stroke across steps) is one undo step: call beginGesture() (B.c1) before the
// first change and endGesture() after the last. Steps that changed nothing are skipped on undo.
namespace bb::model
{
class ProjectState
{
public:
    ProjectState();

    juce::var& project() noexcept { return S; }
    const juce::var& project() const noexcept { return S; }
    void setProject (const juce::var& project); // a new or loaded project: clears the history

    void commit();       // B.commit: remember the state before a change (one undo step)
    void beginGesture(); // B.c1: commit once at the start of a gesture
    void endGesture();   // B.endGesture
    bool undo();         // false: nothing to undo
    bool redo();
    void restore (const juce::String& json); // B.restore: replace the project, undoably

    void setUndoLimit (int steps) { limit = std::max (1, steps); }
    size_t undoSteps() const noexcept { return undoStack.size(); }

    // Called after anything changes the project (an edit the caller made and reported with
    // changed(), an undo, a redo, a restore). The UI re-reads what it shows; the engine recompiles.
    std::function<void()> onChange;
    void changed() { if (onChange) onChange(); }

    juce::String snap() const; // the project as JSON text (for restore)

private:
    juce::var S;
    std::vector<juce::String> undoStack, redoStack;
    bool pending = false;
    int limit = 200;
};
} // namespace bb::model
