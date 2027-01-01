#include "ui/Workspace.h"

#include "platform/SaveLater.h"
#include "platform/AppPaths.h"

namespace bb::ui
{
namespace
{
juce::MouseCursor cursorFor (const juce::String& e)
{
    if (e == "n" || e == "s") return juce::MouseCursor::UpDownResizeCursor;
    if (e == "e" || e == "w") return juce::MouseCursor::LeftRightResizeCursor;
    if (e == "ne" || e == "sw") return juce::MouseCursor::TopRightCornerResizeCursor;
    return juce::MouseCursor::TopLeftCornerResizeCursor;
}

juce::Colour accentOf (const juce::Component& c)
{
    if (auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel()))
        return lf->accent();
    return juce::Colour (0xff5fd6bd);
}
} // namespace

FloatingWindow::FloatingWindow (const juce::String& windowId, const juce::String& windowTitle) : id (windowId), title (windowTitle)
{
    for (auto* b : { &pinButton, &maxButton, &closeButton })
        addAndMakeVisible (b);
    pinButton.setTooltip ("Keep on top: stays above the other windows, even when you click them");
    maxButton.setTooltip ("Maximize or restore (double-click the title bar)");
    closeButton.setTooltip ("Close");
    pinButton.onClick = [this] { if (onPin) onPin(); };
    pinButton.getProperties().set ("guide", "win-pin"); // the tours' pin target (the first showing one)
    maxButton.onClick = [this] { if (onMax) onMax(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setTitle (windowTitle);
}

void FloatingWindow::setContent (juce::Component* c)
{
    if (content != nullptr)
        removeChildComponent (content);
    content = c;
    if (content != nullptr)
        addAndMakeVisible (content);
    resized();
}

void FloatingWindow::paint (juce::Graphics& g)
{
    FrameStats::begin (id);
    const auto r = getLocalBounds().toFloat();
    g.setColour (colours::bg1);
    g.fillRoundedRectangle (r, 8);
    // title bar
    auto bar = r.withHeight (titleHeight);
    g.setGradientFill (juce::ColourGradient (colours::bg3, 0, 0, colours::bg2, 0, bar.getBottom(), false));
    g.fillRoundedRectangle (bar.withHeight (titleHeight + 8), 8);
    g.setColour (colours::bg1);
    g.fillRect (bar.withTop (static_cast<float> (titleHeight)).withHeight (8));
    if (pinned) // pinned windows show a thin mint line along the title bar
    {
        g.setColour (accentOf (*this));
        g.fillRect (bar.withHeight (2).reduced (6, 0));
    }
    // the front window: a small accent mark before its title
    float tx = 12;
    if (front)
    {
        g.setColour (accentOf (*this));
        g.fillRoundedRectangle (12, bar.getCentreY() - 5, 3, 10, 1.5f);
        tx = 21;
    }
    g.setColour (front ? colours::ink : colours::dim);
    g.setFont (font (Face::interSemiBold, 13.5f));
    g.drawText (title, bar.withTrimmedLeft (tx).withTrimmedRight (100), juce::Justification::centredLeft, true);
    g.setColour (colours::line);
    g.drawHorizontalLine (titleHeight, 0, r.getWidth());
    g.setColour (front ? colours::line.brighter (0.3f) : colours::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 8, 1);
    if (content == nullptr)
    {
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 13));
        g.drawText (title + " comes in Phase 4", getLocalBounds().withTrimmedTop (titleHeight), juce::Justification::centred, false);
    }
}

void FloatingWindow::resized()
{
    auto bar = getLocalBounds().removeFromTop (titleHeight).reduced (6, 4);
    for (auto* b : { &closeButton, &maxButton, &pinButton })
    {
        b->setBounds (bar.removeFromRight (26).withSizeKeepingCentre (26, 24));
        bar.removeFromRight (4);
    }
    if (content != nullptr)
        content->setBounds (getLocalBounds().withTrimmedTop (titleHeight + 1).reduced (1));
}

// ---------------------------------------------------------------------------
Workspace::Workspace()
{
    for (const auto& id : WindowLayout::ids())
    {
        auto f = std::make_unique<FloatingWindow> (id, WindowLayout::title (id));
        f->onPin = [this, id] { pin (id); };
        f->onMax = [this, id] { windows.toggleMax (id); apply(); };
        f->onClose = [this, id] { windows.close (id); apply(); };
        auto sh = std::make_unique<WindowShadow>();
        addChildComponent (*sh);
        shadows[id] = std::move (sh);
        addChildComponent (*f);
        frames[id] = std::move (f);
    }
    addMouseListener (&mouse, true); // the workspace's and every window's events
}

Workspace::~Workspace() { removeMouseListener (&mouse); }

void Workspace::resized()
{
    windows.setWorkspaceSize (getWidth(), getHeight());
    if (! loaded)
    {
        loaded = true;
        const auto saved = persist ? juce::JSON::parse (platform::getAppDataFile ("layout.json")) : juce::var();
        if (saved.isObject())
            windows.fromVar (saved);
        windows.setWorkspaceSize (getWidth(), getHeight());
    }
    apply();
}

void Workspace::paint (juce::Graphics& g) { g.fillAll (colours::bg0); }

void Workspace::placeShadows (bool restack)
{
    for (const auto& id : WindowLayout::ids())
    {
        auto& f = *frames.at (id);
        auto& sh = *shadows.at (id);
        sh.follow (f);
        if (windows.win (id).max)
            sh.setVisible (false); // (filling the workspace: no edge to shade)
        if (restack)
            sh.toBehind (&f);
    }
}

void Workspace::apply()
{
    const auto order = windows.stackingOrder();
    for (const auto& id : WindowLayout::ids())
    {
        auto& f = *frames.at (id);
        const auto& w = windows.win (id);
        f.setVisible (w.open);
        f.setBounds (windows.boundsOf (id));
        f.setPinned (w.top);
        f.setFront (windows.front() == id);
    }
    for (const auto& id : order) // bottom to top
        frames.at (id)->toFront (false);
    placeShadows (true);
    save();
    if (onLayoutChanged)
        onLayoutChanged();
}

void Workspace::save() const
{
    if (! persist)
        return;
    platform::saveLater (platform::getAppDataFile ("layout.json"), juce::JSON::toString (windows.toVar()));
}

void Workspace::toggle (const juce::String& id)
{
    windows.toggle (id);
    apply();
    if (windows.buried (id) && onToast)
        onToast (WindowLayout::title (id) + " is under a window that stays on top: right-click its button up top to keep it on top too");
}

void Workspace::openOnlyForTest (const juce::StringArray& ids)
{
    for (const auto& id : WindowLayout::ids())
        if (windows.win (id).open != ids.contains (id))
            ids.contains (id) ? windows.open (id) : windows.close (id);
    apply();
}

double Workspace::dragTitleForTest (const juce::String& id, int toX, int steps, bool alt)
{
    auto& f = *frames.at (id);
    const juce::Point<int> grab (80, 10); // on the title bar
    const auto screen0 = f.localPointToGlobal (grab);
    const int x0 = f.getX();
    const auto ev = [&f, alt] (juce::Point<int> screen)
    {
        const auto p = f.getLocalPoint (nullptr, screen).toFloat();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p,
                                 juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (alt ? juce::ModifierKeys::altModifier : 0)), 0, 0, 0, 0, 0, &f, &f,
                                 juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false);
    };
    onDown (ev (screen0));
    double worst = 0;
    for (int i = 1; i <= steps; ++i)
    {
        const int dx = (toX - x0) * i / steps;
        onDrag (ev (screen0 + juce::Point<int> (dx, 0)));
        applyDrag();
        if (i < steps) // (away from where it may snap)
            worst = std::max (worst, std::abs (static_cast<double> (f.getX() - (x0 + dx))));
    }
    onUp (ev (screen0 + juce::Point<int> (toX - x0, 0)));
    return worst;
}

void Workspace::dragStepForTest (const juce::String& id, int step, juce::Point<int> by)
{
    auto& f = *frames.at (id);
    static juce::Point<int> from;
    if (step == 0)
        from = f.localPointToGlobal (juce::Point<int> (80, 10));
    const auto p = f.getLocalPoint (nullptr, from + by).toFloat();
    const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier), 0, 0, 0, 0, 0, &f, &f,
                              juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false);
    step == 0 ? onDown (e) : step < 0 ? onUp (e) : onDrag (e);
}

double Workspace::resizeForTest (const juce::String& id, int byX, int steps)
{
    auto& f = *frames.at (id);
    const auto grab = f.localPointToGlobal (juce::Point<int> (f.getWidth() - 2, f.getHeight() / 2));
    const auto ev = [this] (juce::Point<int> screen)
    {
        const auto p = getLocalPoint (nullptr, screen).toFloat();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, this, this,
                                 juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false);
    };
    onDown (ev (grab));
    const auto t0 = juce::Time::getHighResolutionTicks();
    for (int i = 1; i <= steps; ++i)
    {
        onDrag (ev (grab + juce::Point<int> (byX * i / steps, 0)));
        applyDrag();
    }
    const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000 / steps;
    onUp (ev (grab));
    return ms;
}

void Workspace::show (const juce::String& id)
{
    windows.open (id);
    apply();
}

void Workspace::pin (const juce::String& id)
{
    windows.pin (id);
    apply();
    if (onToast)
        onToast (WindowLayout::title (id) + (windows.win (id).top ? " stays on top" : " no longer stays on top"));
}

juce::Point<double> Workspace::local (const juce::MouseEvent& e)
{
    // from the screen position: the window being dragged moves under the mouse with every event, so a
    // position measured from it lags a step behind (the window jittered and settled a few pixels off)
    return getLocalPoint (nullptr, e.getScreenPosition()).toDouble();
}

void Workspace::onMove (const juce::MouseEvent& e)
{
    const auto p = local (e);
    const auto edge = windows.edgeAt (p.x, p.y);
    e.eventComponent->setMouseCursor (edge ? cursorFor (edge->e) : juce::MouseCursor::NormalCursor);
}

void Workspace::onDown (const juce::MouseEvent& e)
{
    if (dynamic_cast<juce::Button*> (e.eventComponent) != nullptr || ! e.mods.isLeftButtonDown())
        return;
    const auto p = local (e);
    if (const auto edge = windows.edgeAt (p.x, p.y))
    {
        windows.beginResize (*edge, p.x, p.y);
        if (onHint)
            onHint ("Resizing " + WindowLayout::title (edge->id) + ": edges snap to the workspace and other windows; hold Alt to place freely");
        apply();
        return;
    }
    const auto id = windows.windowAt (p.x, p.y);
    if (id.isEmpty())
        return;
    if (windows.front() != id)
    {
        windows.focus (id);
        apply();
    }
    auto& f = *frames.at (id);
    if (f.isOnTitleBar (e.getEventRelativeTo (&f).getPosition()))
        windows.beginDrag (id, p.x, p.y);
}

void Workspace::onDrag (const juce::MouseEvent& e)
{
    if (! windows.interacting())
        return;
    pendingDrag = local (e);
    pendingAlt = e.mods.isAltDown();
}

void Workspace::applyDrag()
{
    if (! pendingDrag || ! windows.interacting())
        return;
    windows.moveTo (pendingDrag->x, pendingDrag->y, pendingAlt);
    pendingDrag.reset();
    for (const auto& id : WindowLayout::ids())
        frames.at (id)->setBounds (windows.boundsOf (id));
    placeShadows (false);
}

void Workspace::onUp (const juce::MouseEvent&)
{
    applyDrag(); // (where the mouse was let go)
    if (! windows.interacting())
        return;
    windows.end();
    apply();
}

void Workspace::onDoubleClick (const juce::MouseEvent& e)
{
    if (dynamic_cast<juce::Button*> (e.eventComponent) != nullptr)
        return;
    const auto p = local (e);
    if (const auto edge = windows.edgeAt (p.x, p.y))
    {
        windows.stretch (*edge);
        apply();
        return;
    }
    const auto id = windows.windowAt (p.x, p.y);
    if (id.isNotEmpty() && frames.at (id)->isOnTitleBar (e.getEventRelativeTo (frames.at (id).get()).getPosition()))
    {
        windows.toggleMax (id);
        apply();
    }
}
} // namespace bb::ui
