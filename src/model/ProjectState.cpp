#include "model/ProjectState.h"

#include "model/JsValue.h"
#include "model/Project.h"

namespace bb::model
{
ProjectState::ProjectState() : S (demo()) {}

juce::String ProjectState::snap() const { return projectToJson (S); }

void ProjectState::setProject (const juce::var& project)
{
    S = project;
    undoStack.clear();
    redoStack.clear();
    pending = false;
    changed();
}

void ProjectState::commit()
{
    undoStack.push_back (snap());
    while (static_cast<int> (undoStack.size()) > limit)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void ProjectState::beginGesture()
{
    if (! pending)
    {
        commit();
        pending = true;
    }
}

void ProjectState::endGesture() { pending = false; }

bool ProjectState::undo()
{
    const auto cur = snap();
    while (! undoStack.empty() && undoStack.back() == cur) // steps that changed nothing
        undoStack.pop_back();
    if (undoStack.empty())
        return false;
    redoStack.push_back (cur);
    js::parseJson (undoStack.back(), S);
    undoStack.pop_back();
    changed();
    return true;
}

bool ProjectState::redo()
{
    const auto cur = snap();
    while (! redoStack.empty() && redoStack.back() == cur)
        redoStack.pop_back();
    if (redoStack.empty())
        return false;
    undoStack.push_back (cur);
    js::parseJson (redoStack.back(), S);
    redoStack.pop_back();
    changed();
    return true;
}

void ProjectState::restore (const juce::String& json)
{
    commit();
    js::parseJson (json, S);
    changed();
}
} // namespace bb::model
