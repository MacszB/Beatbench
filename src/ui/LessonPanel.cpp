#include "ui/LessonPanel.h"

#include "ui/AssistantDock.h"
#include "ui/Theme.h"
#include "ui/Workspace.h"
#include "model/JsValue.h"

#include <utility>

namespace bb::ui
{
namespace
{
const juce::Colour mint (0xff5fd6bd);
constexpr int W = 348, pad = 16;

float textHeight (const juce::AttributedString& a, int w)
{
    juce::TextLayout l;
    l.createLayout (a, static_cast<float> (w));
    return l.getHeight();
}
} // namespace

LessonPanel::LessonPanel (model::ProjectState& s) : state (s)
{
    setInterceptsMouseClicks (false, true); // clicks go through, except on the card
    addChildComponent (card);
}

int LessonPanel::cardWidth() const
{
    const auto at = home && ! moved && ! picking ? home() : juce::Rectangle<int>();
    return at.isEmpty() ? std::min (W, std::max (200, getWidth() - 16)) : at.getWidth();
}

void LessonPanel::choose (const juce::String& lastGenre, int lastStep)
{
    lesson = {};
    picking = true;
    moved = false;
    resumeGenre = lastGenre;
    resumeStep = lastStep;
    card.genres.clear();
    if (lastGenre.isNotEmpty())
    {
        auto* b = card.genres.add (new juce::TextButton ("Continue: " + assistant::makeLesson (lastGenre).title + ", step " + juce::String (lastStep + 1)));
        b->setColour (juce::TextButton::buttonColourId, mint.withAlpha (.5f));
        b->onClick = [this] { juce::MessageManager::callAsync ([self = juce::Component::SafePointer<LessonPanel> (this)] { if (self != nullptr) self->start (self->resumeGenre, self->resumeStep); }); };
        card.addAndMakeVisible (b);
    }
    for (auto& g : assistant::lessonGenres())
    {
        auto* b = card.genres.add (new juce::TextButton (g.title.upToFirstOccurrenceOf (" (", false, false)));
        b->onClick = [this, id = g.id] { juce::MessageManager::callAsync ([self = juce::Component::SafePointer<LessonPanel> (this), id] { if (self != nullptr) self->start (id); }); };
        card.addAndMakeVisible (b);
    }
    shown.clear();
    setVisible (true);
    card.setVisible (true);
    place (true);
    startTimerHz (12);
}

void LessonPanel::start (const juce::String& genre, int step)
{
    picking = false;
    card.genres.clear();
    lesson = assistant::makeLesson (genre);
    moved = false;
    setVisible (true);
    card.setVisible (true);
    go (step);
    startTimerHz (12);
}

void LessonPanel::end()
{
    stopTimer();
    picking = false;
    lesson = {};
    spot = {};
    cells.clear();
    card.setVisible (false);
    setVisible (false);
    if (onHome)
        onHome (0);
}

void LessonPanel::go (int step)
{
    if (lesson.steps.empty())
        return;
    index = juce::jlimit (0, stepCount() - 1, step);
    progress.begin (lesson.steps[static_cast<size_t> (index)], state.project());
    hints.clear();
    hintChannel.clear();
    revealed.clear();
    shown.clear();
    if (onPlace)
        onPlace (lesson.genre, index);
    timerCallback();
}

void LessonPanel::showMe()
{
    const int p = progress.current();
    if (p < 0 || lesson.steps.empty())
        return;
    const auto& part = lesson.steps[static_cast<size_t> (index)].parts[static_cast<size_t> (p)];
    if (! part.example)
        return;
    const auto acts = part.example (state.project());
    if (! acts.isEmpty() && runExample)
        runExample (acts);
    if (part.choice || ! part.done) // (the example may be the sound that was there)
        progress.tick (static_cast<size_t> (p));
    timerCallback();
}

namespace
{
bool isHint (const juce::String& target) { return target.startsWith ("rack-cells:") || target.startsWith ("roll-notes:"); }

// the floating windows in front of the one `in` is in, in the overlay's coordinates
std::vector<juce::Rectangle<int>> windowsOver (juce::Component& in, juce::Component& overlay)
{
    std::vector<juce::Rectangle<int>> out;
    for (auto* c = &in; c != nullptr; c = c->getParentComponent())
        if (auto* parent = c->getParentComponent(); parent != nullptr && dynamic_cast<FloatingWindow*> (c) != nullptr)
            for (int i = parent->getIndexOfChildComponent (c) + 1; i < parent->getNumChildComponents(); ++i)
                if (auto* o = dynamic_cast<FloatingWindow*> (parent->getChildComponent (i)); o != nullptr && o->isVisible())
                    out.push_back (overlay.getLocalArea (parent, o->getBounds()));
    return out;
}
} // namespace

bool LessonPanel::behind (const juce::String& hint) const
{
    if (! root)
        return false;
    const auto s = findSpot (root(), hint);
    if (s.in == nullptr)
        return false;
    auto& overlay = const_cast<LessonPanel&> (*this);
    const auto covers = windowsOver (*s.in, overlay);
    size_t hidden = 0;
    for (auto& a : s.areas)
    {
        juce::RectangleList<int> left (visiblePart (*s.in, a, overlay));
        for (auto& c : covers)
            left.subtract (c);
        int area = 0;
        for (auto& r : left)
            area += r.getWidth() * r.getHeight();
        hidden += area * 2 < a.getWidth() * a.getHeight();
    }
    return ! covers.empty() && hidden * 2 > s.areas.size();
}

juce::String LessonPanel::targetNow (bool& windowClosed) const
{
    windowClosed = false;
    const int p = progress.current();
    if (picking || lesson.steps.empty() || p < 0)
        return {};
    const auto& part = lesson.steps[static_cast<size_t> (index)].parts[static_cast<size_t> (p)];
    if (! part.target)
        return {};
    const auto t = part.target (state.project());
    const auto u = ui ? ui() : assistant::LessonUi {};
    // its window (or the browser) is closed, or under another one: the button that brings it up
    const auto w = t.startsWith ("browser") ? juce::String ("browser") : windowOfGuide (t);
    if (w.isNotEmpty() && (u.open.count (w) == 0 || (isHint (t) && behind (t))))
    {
        windowClosed = true;
        return w == "sc" ? juce::String ("auto-sc") : "btn-" + w;
    }
    return t;
}

void LessonPanel::findHints()
{
    hints.clear();
    if (picking || lesson.steps.empty())
        return;
    const auto& parts = lesson.steps[static_cast<size_t> (index)].parts;
    const auto& S = state.project();
    const auto u = ui ? ui() : assistant::LessonUi {};
    const auto sel = js::get (S, "sel").toString();
    const int now = progress.current(); // (-1: all done)
    for (size_t i = 0; i < parts.size() && (now < 0 || static_cast<int> (i) <= now); ++i)
    {
        const auto t = parts[i].target ? parts[i].target (S) : juce::String();
        if (! isHint (t))
            continue;
        const bool notes = t.startsWith ("roll-notes:");
        if (notes && (static_cast<int> (i) == now || hintChannel.count (i) == 0))
            hintChannel[i] = sel;
        if (u.open.count (notes ? "roll" : "rack") > 0 && (! notes || hintChannel[i] == sel))
            hints.addIfNotAlreadyThere (t);
    }
}

void LessonPanel::follow (bool reveal)
{
    juce::Rectangle<int> now;
    std::vector<Cell> small;
    const auto look = [&] (const juce::String& id, bool scroll, bool hint)
    {
        juce::Rectangle<int> all;
        if (const auto s = findSpot (root(), id, scroll); s.in != nullptr)
        {
            const auto covers = hint ? windowsOver (*s.in, *this) : std::vector<juce::Rectangle<int>>();
            for (auto& a : s.areas)
                if (const auto r = visiblePart (*s.in, a, *this); ! r.isEmpty())
                {
                    all = all.isEmpty() ? r : all.getUnion (r);
                    if (hint)
                        small.push_back ({ r, covers });
                }
        }
        return all;
    };
    if (root)
    {
        if (pointing.isNotEmpty())
            now = look (pointing, reveal, isHint (pointing));
        for (auto& h : hints)
            if (h != pointing)
                look (h, false, true);
    }
    if (now == spot && small == cells)
        return;
    // (only what changes is drawn again: this can happen on every frame)
    const auto redraw = [this]
    {
        for (auto& c : cells)
            repaint (c.area.expanded (4));
        repaint (spot.expanded (14));
    };
    redraw();
    spot = now;
    cells = std::move (small);
    redraw();
}

void LessonPanel::timerCallback()
{
    if (! isVisible())
        return;
    if (! picking && ! lesson.steps.empty())
        progress.update (lesson.steps[static_cast<size_t> (index)], state.project(), ui ? ui() : assistant::LessonUi {});
    bool closed = false;
    pointing = targetNow (closed);
    // scrolled to once, when the ring first goes there
    const bool reveal = pointing.isNotEmpty() && pointing != revealed;
    revealed = pointing;
    findHints();
    follow (reveal);
    const bool changed = spot != placedFor;
    juce::String key;
    if (picking)
        key = "pick";
    else if (! lesson.steps.empty())
    {
        key << lesson.genre << index << (closed ? "c" : "o") << (card.compact ? "s" : "l");
        for (size_t i = 0; i < lesson.steps[static_cast<size_t> (index)].parts.size(); ++i)
            key << (progress.isDone (i) ? "1" : "0");
    }
    wide = closed;
    const bool relayout = key != shown;
    shown = key;
    if (relayout || changed)
    {
        placedFor = spot;
        place (relayout);
        card.repaint();
    }
}

void LessonPanel::place (bool force)
{
    if (! card.isVisible() || getWidth() < 50)
        return;
    auto free = getLocalBounds().withTrimmedTop (60).reduced (8);
    int h = card.layout (nullptr, card.compact);
    const auto at0 = home && ! moved && ! picking ? home() : juce::Rectangle<int>();
    if (! picking && h > (at0.isEmpty() ? free.getHeight() : at0.getHeight()))
        h = card.layout (nullptr, true); // (a low window: only what to do now)
    const int w = cardWidth();
    h = std::min (h, free.getHeight());
    auto r = card.getBounds().withSize (w, h);
    if (const auto at = at0; ! at.isEmpty())
    {
        // over the assistant: nothing it points at is there
        card.setBounds (at.withHeight (std::min (h, at.getHeight())));
        card.resized();
        if (onHome)
            onHome (card.getHeight() + 8);
        return;
    }
    if (onHome)
        onHome (0);
    const auto avoid = spot.expanded (14);
    const auto fits = [&] (juce::Rectangle<int> c) { return free.contains (c) && (spot.isEmpty() || ! c.intersects (avoid)); };
    if (r.getX() == 0 && r.getY() == 0)
        r.setPosition (free.getRight() - w, free.getBottom() - h);
    if (moved || (! force && fits (r)))
        r = r.constrainedWithin (free); // (where the user put it)
    else if (picking)
        r = r.withCentre (free.getCentre());
    else if (! fits (r))
    {
        // the corner that covers the least of what it points at, the nearest one if several are free
        juce::Rectangle<int> best;
        double cost = 1e18;
        for (auto c : { juce::Point<int> (free.getRight() - w, free.getBottom() - h), juce::Point<int> (free.getX(), free.getBottom() - h),
                        juce::Point<int> (free.getRight() - w, free.getY()), juce::Point<int> (free.getX(), free.getY()), juce::Point<int> (free.getCentreX() - w / 2, free.getBottom() - h),
                        juce::Point<int> (free.getCentreX() - w / 2, free.getY()) })
        {
            const auto at = r.withPosition (c);
            const auto o = at.getIntersection (avoid);
            const double k = o.getWidth() * static_cast<double> (o.getHeight()) * 1000 + at.getCentre().getDistanceFrom (r.getCentre());
            if (k < cost)
            {
                cost = k;
                best = at;
            }
        }
        r = best;
    }
    card.setBounds (r);
    card.resized();
}

void LessonPanel::paint (juce::Graphics& g)
{
    // suggested steps and notes: dashed outlines; the control to use: a ring
    for (auto& c : cells)
    {
        const juce::Graphics::ScopedSaveState keep (g);
        for (auto& o : c.covers)
            g.excludeClipRegion (o);
        juce::Path p, dashed;
        p.addRoundedRectangle (c.area.toFloat().reduced (.5f), 4);
        const float d[] = { 4, 3 };
        juce::PathStrokeType (2).createDashedStroke (dashed, p, d, 2);
        g.setColour (juce::Colours::black.withAlpha (.45f));
        g.strokePath (p, juce::PathStrokeType (2.5f));
        g.setColour (mint);
        g.fillPath (dashed);
    }
    if (! spot.isEmpty() && ! isHint (pointing))
    {
        const auto r = spot.expanded (5).toFloat();
        for (int i = 3; i > 0; --i)
        {
            g.setColour (mint.withAlpha (.12f));
            g.drawRoundedRectangle (r, 8, 2.0f + 3.0f * static_cast<float> (i));
        }
        g.setColour (mint);
        g.drawRoundedRectangle (r, 8, 2.5f);
    }
}

// ---------------------------------------------------------------------------
LessonPanel::Card::Card (LessonPanel& p) : o (p)
{
    for (auto* b : { &back, &show, &next, &close, &small })
        addAndMakeVisible (b);
    close.setTooltip ("Close the tutorial (it remembers where you were)");
    small.setTooltip ("Show less, or everything");
    show.setTooltip ("Does this one for you, as an example. Ctrl+Z takes it back");
    back.onClick = [this] { o.go (o.index - 1); };
    next.onClick = [this]
    {
        if (o.index + 1 < o.stepCount())
            return o.go (o.index + 1);
        if (o.onPlace)
            o.onPlace ({}, 0);
        o.end();
    };
    show.onClick = [this] { o.showMe(); };
    close.onClick = [this] { o.end(); };
    small.onClick = [this]
    {
        compact = ! compact;
        o.timerCallback();
    };
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

int LessonPanel::Card::layout (juce::Graphics* g, bool less)
{
    lines.clear();
    const int w = o.cardWidth(), tw = w - 2 * pad;
    int y = 12;
    const auto heading = [&] (const juce::String& t, juce::Colour c, float size, int h, int right)
    {
        if (g != nullptr)
        {
            g->setColour (c);
            g->setFont (font (Face::interSemiBold, size));
            g->drawText (t, pad, y, tw - right, h, juce::Justification::centredLeft, true);
        }
        y += h;
    };
    const auto words = [&] (const juce::String& t, juce::Colour c, int x, int width)
    {
        const auto a = markdown (t, c, 14);
        const float h = textHeight (a, width);
        if (g != nullptr)
            a.draw (*g, juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y), static_cast<float> (width), h + 4));
        y += juce::roundToInt (std::ceil (h));
    };
    if (o.picking)
    {
        heading ("What do you want to make?", colours::ink, 17, 26, 30);
        y += 6;
        words ("Pick a genre and I'll walk you through a whole beat. You choose the sounds and place the notes, I say where to click.", colours::dim, pad, tw);
        y += 12;
        const bool resume = o.resumeGenre.isNotEmpty();
        const int n = genres.size() - (resume ? 1 : 0);
        return y + (resume ? 38 : 0) + (n + 2) / 3 * 34 + 10;
    }
    if (o.lesson.steps.empty())
        return y;
    const auto& st = o.lesson.steps[static_cast<size_t> (o.index)];
    heading (o.lesson.title + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 step ")) + juce::String (o.index + 1) + " of " + juce::String (o.stepCount()), mint, 13, 20, 60);
    if (g != nullptr)
    {
        const auto bar = juce::Rectangle<int> (pad, y + 6, tw, 4).toFloat();
        g->setColour (colours::bg0);
        g->fillRoundedRectangle (bar, 2);
        g->setColour (mint);
        g->fillRoundedRectangle (bar.withWidth (bar.getWidth() * static_cast<float> (o.index + 1) / static_cast<float> (o.stepCount())), 2);
    }
    y += 18;
    heading (st.title, colours::ink, 18, 26, 0);
    y += 4;
    if (! less)
    {
        words (st.why, colours::dim, pad, tw);
        y += 12;
    }
    const int cur = o.progress.current();
    for (size_t i = 0; i < st.parts.size(); ++i)
    {
        const bool done = o.progress.isDone (i), now = static_cast<int> (i) == cur;
        if (less && ! now)
        {
            lines.push_back ({});
            continue;
        }
        const int top = y;
        y += 7;
        const auto text = now && o.wide ? "First bring up its window with the button that is ringed. " + st.parts[i].text : st.parts[i].text;
        const int textTop = y;
        {
            // (its height first, for the background)
            const int h = juce::roundToInt (std::ceil (textHeight (markdown (text, colours::ink, 14), tw - 36)));
            if (g != nullptr && now)
            {
                g->setColour (mint.withAlpha (.10f));
                g->fillRoundedRectangle (juce::Rectangle<int> (pad - 6, top, tw + 12, h + 14).toFloat(), 8);
            }
        }
        words (text, done ? colours::dim : now ? colours::ink : colours::ink.withAlpha (.72f), pad + 28, tw - 36);
        if (g != nullptr)
        {
            const auto box = juce::Rectangle<int> (pad + 2, textTop, 17, 17).toFloat();
            g->setColour (done ? mint : colours::dim);
            if (done)
            {
                g->fillRoundedRectangle (box, 5);
                juce::Path t;
                t.startNewSubPath (box.getX() + 4, box.getCentreY());
                t.lineTo (box.getX() + 7.5f, box.getBottom() - 5);
                t.lineTo (box.getRight() - 4, box.getY() + 5);
                g->setColour (colours::bg0);
                g->strokePath (t, juce::PathStrokeType (2));
            }
            else
                g->drawRoundedRectangle (box, 5, 1.5f);
        }
        y += 7;
        lines.push_back ({ pad - 6, top, tw + 12, y - top });
        y += 2;
    }
    if (cur < 0)
    {
        y += 4;
        heading (o.index + 1 < o.stepCount() ? "Done. Press Next when you like how it sounds." : "That's the whole beat. Well done!", mint, 14, 22, 0);
    }
    return y + 10 + 30 + 14;
}

void LessonPanel::Card::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1);
    g.setColour (colours::bg2);
    g.fillRoundedRectangle (r, 12);
    g.setColour (mint.withAlpha (.8f));
    g.drawRoundedRectangle (r, 12, 1.5f);
    const int full = layout (nullptr, compact);
    layout (&g, compact || (! o.picking && full > getHeight()));
}

void LessonPanel::Card::resized()
{
    close.setBounds (getWidth() - 34, 10, 24, 24);
    small.setBounds (getWidth() - 62, 10, 24, 24);
    for (auto* b : { &back, &show, &next, &small })
        b->setVisible (! o.picking);
    if (o.picking)
    {
        const int gaps = 6, cw = (getWidth() - 2 * pad - 2 * gaps) / 3;
        const bool resume = o.resumeGenre.isNotEmpty();
        const int n = genres.size() - (resume ? 1 : 0), rowsH = (n + 2) / 3 * 34 + (resume ? 38 : 0);
        int y = getHeight() - 10 - rowsH;
        if (resume)
        {
            genres[0]->setBounds (pad, y, getWidth() - 2 * pad, 32);
            y += 38;
        }
        for (int i = 0; i < n; ++i)
            genres[i + (resume ? 1 : 0)]->setBounds (pad + (i % 3) * (cw + gaps), y + i / 3 * 34, cw, 28);
        return;
    }
    if (o.lesson.steps.empty())
        return;
    auto b = getLocalBounds().reduced (pad, 14).removeFromBottom (30);
    next.setBounds (b.removeFromRight (84));
    b.removeFromRight (8);
    show.setBounds (b.removeFromRight (96));
    back.setBounds (b.removeFromLeft (64));
    back.setEnabled (o.index > 0);
    const int cur = o.progress.current();
    show.setEnabled (cur >= 0 && o.lesson.steps[static_cast<size_t> (o.index)].parts[static_cast<size_t> (cur)].example != nullptr);
    next.setButtonText (o.index + 1 == o.stepCount() ? "Finish" : cur < 0 ? "Next" : "Skip");
    next.setColour (juce::TextButton::buttonColourId, cur < 0 ? mint.withAlpha (.55f) : colours::buttonTop);
}

void LessonPanel::Card::mouseDown (const juce::MouseEvent& e)
{
    // a click on a line ticks it (or unticks it); anywhere else the card can be dragged
    if (! o.picking)
        for (size_t i = 0; i < lines.size(); ++i)
            if (lines[i].contains (e.getPosition()))
            {
                o.progress.tick (i);
                o.timerCallback();
                return;
            }
    dragger.startDraggingComponent (this, e);
}

void LessonPanel::Card::mouseDrag (const juce::MouseEvent& e)
{
    for (auto& l : lines)
        if (l.contains (e.getMouseDownPosition()))
            return;
    if (e.getDistanceFromDragStart() < 4 && ! o.moved)
        return;
    dragger.dragComponent (this, e, nullptr);
    if (! std::exchange (o.moved, true) && o.onHome)
        o.onHome (0);
}
} // namespace bb::ui
