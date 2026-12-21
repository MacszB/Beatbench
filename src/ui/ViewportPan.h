#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// B.pan everywhere: a middle-drag over any scrolling panel (settings, the vocal studio's lists, the
// sidechain, the sampler, the MIDI windows, the assistant) moves it, as the playlist and the rack do.
// Installed once as a global mouse listener; views that pan themselves are marked "ownPan".
namespace bb::ui
{
class ViewportPan final : public juce::MouseListener
{
public:
    void mouseDown (const juce::MouseEvent& e) override
    {
        view = nullptr;
        if (! e.mods.isMiddleButtonDown())
            return;
        for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
        {
            if (c->getProperties().contains ("ownPan"))
                return;
            if (auto* v = dynamic_cast<juce::Viewport*> (c))
            {
                view = v;
                start = v->getViewPosition();
                from = e.getScreenPosition();
                return;
            }
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (view != nullptr)
            view->setViewPosition (start - (e.getScreenPosition() - from)); // the content follows the hand
    }
    void mouseUp (const juce::MouseEvent&) override { view = nullptr; }

private:
    juce::Component::SafePointer<juce::Viewport> view;
    juce::Point<int> start, from;
};
} // namespace bb::ui
