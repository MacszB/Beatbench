#include "ui/Guide.h"

#include "model/JsValue.h"
#include "ui/Theme.h"

namespace bb::ui
{
juce::Component* findGuide (juce::Component& root, const juce::String& id)
{
    if (! root.isShowing())
        return nullptr;
    if (const auto g = root.getProperties()["guide"].toString(); g.isNotEmpty() && juce::StringArray::fromTokens (g, " ", "").contains (id))
        return &root;
    for (auto* c : root.getChildren())
        if (auto* f = findGuide (*c, id))
            return f;
    return nullptr;
}

static Spot exactSpot (juce::Component& c, const juce::String& id, bool reveal)
{
    if (! c.isShowing())
        return {};
    if (auto* s = dynamic_cast<SpotSource*> (&c))
        if (auto a = s->spotsFor (id, reveal); ! a.empty())
            return { &c, std::move (a) };
    for (auto* k : c.getChildren())
        if (auto f = exactSpot (*k, id, reveal); f.in != nullptr)
            return f;
    return {};
}

Spot findSpot (juce::Component& root, const juce::String& id, bool reveal)
{
    if (auto f = exactSpot (root, id, reveal); f.in != nullptr)
        return f;
    if (auto* c = findGuide (root, id))
        return { c, { c->getLocalBounds() } };
    return {};
}

juce::Rectangle<int> visiblePart (juce::Component& in, juce::Rectangle<int> area, juce::Component& overlay)
{
    auto r = overlay.getLocalArea (&in, area.getIntersection (in.getLocalBounds()));
    for (auto* p = in.getParentComponent(); p != nullptr && p != overlay.getParentComponent(); p = p->getParentComponent())
        if (dynamic_cast<juce::Viewport*> (p) != nullptr)
            r = r.getIntersection (overlay.getLocalArea (p, p->getLocalBounds()));
    return r.getIntersection (overlay.getLocalBounds());
}

juce::String windowOfGuide (const juce::String& t)
{
    for (auto w : { "rack", "roll", "list", "mix", "voc", "sc", "smp", "graph" })
        if (t.startsWith (juce::String (w) + "-"))
            return w;
    return {};
}

TourOverlay::Bubble::Bubble()
{
    for (auto* b : { &next, &skip })
        addAndMakeVisible (b);
    next.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5fd6bd).withAlpha (.5f));
}

int TourOverlay::Bubble::heightFor (int w) const
{
    juce::AttributedString a;
    a.append (text, font (Face::interRegular, 14), colours::ink);
    juce::TextLayout l;
    l.createLayout (a, static_cast<float> (w - 28));
    return static_cast<int> (l.getHeight()) + 66;
}

void TourOverlay::Bubble::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1);
    g.setColour (colours::bg2);
    g.fillRoundedRectangle (r, 10);
    g.setColour (juce::Colour (0xff5fd6bd));
    g.drawRoundedRectangle (r, 10, 1.5f);
    juce::AttributedString a;
    a.append (text, font (Face::interRegular, 14), colours::ink);
    juce::TextLayout l;
    l.createLayout (a, static_cast<float> (getWidth() - 28));
    l.draw (g, juce::Rectangle<float> (14, 12, static_cast<float> (getWidth() - 28), l.getHeight()));
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    g.drawText (count, 14, getHeight() - 38, 100, 28, juce::Justification::centredLeft, false);
}

void TourOverlay::Bubble::resized()
{
    auto r = getLocalBounds().reduced (12, 10).removeFromBottom (28);
    next.setBounds (r.removeFromRight (70));
    r.removeFromRight (6);
    skip.setBounds (r.removeFromRight (60));
}

TourOverlay::TourOverlay()
{
    setInterceptsMouseClicks (false, true); // clicks go through, except on the bubble
    setWantsKeyboardFocus (true);
    addChildComponent (bubble);
    bubble.next.onClick = [this]
    {
        if (++index >= steps.size())
            end();
        else
            showStep();
    };
    bubble.skip.onClick = [this] { end(); };
}

void TourOverlay::start (const juce::Array<juce::var>& s)
{
    if (s.isEmpty())
        return;
    steps = s;
    index = 0;
    setVisible (true);
    toFront (false);
    showStep();
    startTimerHz (20);
}

void TourOverlay::end()
{
    steps.clear();
    target = nullptr;
    stopTimer();
    bubble.setVisible (false);
    setVisible (false);
}

void TourOverlay::showStep()
{
    const auto st = steps[index];
    const auto t = js::get (st, "target").toString();
    if (prepare)
        prepare (t);
    find (t, true);
    bubble.text = js::get (st, "text").toString();
    bubble.count = steps.size() > 1 ? juce::String (index + 1) + " of " + juce::String (steps.size()) : juce::String();
    bubble.next.setButtonText (index == steps.size() - 1 ? "Done" : "Next");
    bubble.setVisible (true);
    // the window may open a moment later: look again then
    juce::Component::SafePointer<TourOverlay> self (this);
    juce::Timer::callAfterDelay (150, [self, t]
    {
        if (self != nullptr && self->isRunning())
            self->find (t, true);
    });
    place();
    repaint();
    grabKeyboardFocus();
}

void TourOverlay::find (const juce::String& id, bool reveal)
{
    target = nullptr;
    area = {};
    if (root)
        if (const auto s = findSpot (root(), id, reveal); s.in != nullptr)
        {
            target = s.in;
            for (auto& a : s.areas)
                area = area.isEmpty() ? a : area.getUnion (a);
        }
    if (target == nullptr && fallback)
        if (target = fallback (id); target != nullptr)
            area = target->getLocalBounds();
}

void TourOverlay::place()
{
    if (! isRunning())
        return;
    const int bw = std::min (320, getWidth() - 16), bh = bubble.heightFor (bw);
    if (target == nullptr || ! target->isShowing())
    {
        // nothing to point at: the bubble in the middle, a little up
        spot = {};
        bubble.setBounds ((getWidth() - bw) / 2, getHeight() * 3 / 10, bw, bh);
        return;
    }
    const auto r = visiblePart (*target, area, *this); // (inside what clips it: a scrolled view)
    spot = r.expanded (6);
    int top = r.getBottom() + 14;
    if (top + bh > getHeight() - 8)
        top = std::max (8, r.getY() - bh - 14);
    bubble.setBounds (juce::jlimit (8, std::max (8, getWidth() - bw - 8), r.getCentreX() - bw / 2), top, bw, bh);
}

void TourOverlay::timerCallback() { follow(); }

void TourOverlay::follow()
{
    if (! isRunning())
        return;
    find (js::get (steps[index], "target").toString(), false); // (it moves when its window is moved, resized or scrolled)
    const auto was = std::make_pair (spot, bubble.getBounds());
    place();
    if (was != std::make_pair (spot, bubble.getBounds()))
        repaint();
}

void TourOverlay::paint (juce::Graphics& g)
{
    if (spot.isEmpty())
        return;
    // a soft dim around the target and a mint ring on it
    juce::Path p;
    p.addRectangle (getLocalBounds().toFloat());
    p.addRoundedRectangle (spot.toFloat(), 8);
    p.setUsingNonZeroWinding (false);
    g.setColour (juce::Colours::black.withAlpha (.28f));
    g.fillPath (p);
    g.setColour (juce::Colour (0xff5fd6bd));
    g.drawRoundedRectangle (spot.toFloat(), 8, 2.0f);
}

void TourOverlay::resized()
{
    place();
    repaint();
}

bool TourOverlay::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        end();
        return true;
    }
    if (k == juce::KeyPress::returnKey || k == juce::KeyPress::rightKey)
    {
        bubble.next.triggerClick();
        return true;
    }
    return false;
}
} // namespace bb::ui
