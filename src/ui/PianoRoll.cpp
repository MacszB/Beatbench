#include "ui/PianoRoll.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <map>

namespace bb::ui
{
namespace
{
bool isBlack (int n) { const int k = ((n % 12) + 12) % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
juce::String noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1); // middle C (60) = C4, the octave setting's default
}
double q8 (double v) { return std::round (v / PianoRoll::FREE) * PianoRoll::FREE; }
} // namespace

PianoRoll::PianoRoll (model::ProjectState& st) : state (st)
{
    toolsButton.setTooltip ("Tools: quantize, humanize, legato, strum, octave up or down (the selected notes, or all of them)");
    toolsButton.onClick = [this] { showTools(); };
    addAndMakeVisible (toolsButton);
}

void PianoRoll::applyTool (const std::function<void (juce::Array<juce::var>&, double)>& fn)
{
    // roll.js tools: the selected notes, or every note when none is selected; one undo step
    auto* ns = notes().getArray();
    if (ns == nullptr)
        return;
    pruneSelection();
    juce::Array<juce::var> target = selection.isEmpty() ? *ns : selection;
    state.commit();
    fn (target, js::toNumber (model::curPat (state.project()), "len"));
    state.changed();
    repaint();
}

void PianoRoll::showTools()
{
    juce::PopupMenu m;
    const double sz = 1; // the snap size (a step)
    m.addItem ("Quantize starts (Ctrl+Q)", [this, sz] { applyTool ([sz] (auto& t, double len) {
        for (auto& n : t) js::set (n, "s", q8 (juce::jlimit (0.0, len - std::min (js::toNumber (n, "l"), len), std::round (js::toNumber (n, "s") / sz) * sz))); }); });
    m.addItem ("Quantize starts and lengths", [this, sz] { applyTool ([sz] (auto& t, double len) {
        for (auto& n : t)
        {
            const double s = q8 (juce::jlimit (0.0, len - sz, std::round (js::toNumber (n, "s") / sz) * sz));
            double l = std::round (js::toNumber (n, "l") / sz) * sz;
            js::set (n, "s", s);
            js::set (n, "l", q8 (juce::jlimit (sz, len - s, l == 0 ? sz : l)));
        } }); });
    m.addItem ("Humanize timing and velocity", [this] { applyTool ([] (auto& t, double len) {
        juce::Random r;
        for (auto& n : t)
        {
            const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
            js::set (n, "v", juce::jlimit (.1, 1.0, std::round (v * (.82 + r.nextDouble() * .3) * 100) / 100));
            js::set (n, "s", q8 (juce::jlimit (0.0, len - js::toNumber (n, "l"), js::toNumber (n, "s") + (r.nextDouble() - .5) * .3)));
        } }); });
    m.addItem ("Legato (stretch to the next note)", [this] { applyTool ([this] (auto& t, double len) {
        std::vector<double> starts;
        for (auto& n : *notes().getArray()) starts.push_back (js::toNumber (n, "s"));
        std::sort (starts.begin(), starts.end());
        for (auto& n : t)
        {
            const double s = js::toNumber (n, "s");
            double next = len;
            for (auto x : starts) if (x > s + FREE / 2) { next = x; break; }
            js::set (n, "l", q8 (next - s));
        } }); });
    m.addItem ("Strum chords", [this] { applyTool ([] (auto& t, double) {
        std::map<double, std::vector<juce::var>> by;
        for (auto& n : t) by[js::toNumber (n, "s")].push_back (n);
        for (auto& [s, g] : by)
        {
            std::sort (g.begin(), g.end(), [] (auto& a, auto& b) { return js::toNumber (a, "p") < js::toNumber (b, "p"); });
            for (size_t i = 0; i < g.size(); ++i)
            {
                const double d = static_cast<double> (i) * .25, l = js::toNumber (g[i], "l");
                if (l > d + FREE) { js::set (g[i], "s", q8 (s + d)); js::set (g[i], "l", q8 (l - d)); }
            }
        } }); });
    m.addItem ("Octave up", [this] { applyTool ([] (auto& t, double) {
        for (auto& n : t) if (js::toNumber (n, "p") + 12 > HI) return;
        for (auto& n : t) js::set (n, "p", js::toNumber (n, "p") + 12); }); });
    m.addItem ("Octave down", [this] { applyTool ([] (auto& t, double) {
        for (auto& n : t) if (js::toNumber (n, "p") - 12 < LO) return;
        for (auto& n : t) js::set (n, "p", js::toNumber (n, "p") - 12); }); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolsButton));
}

void PianoRoll::refresh()
{
    // a different channel or pattern: scroll so its notes (or middle C) are in the middle
    const auto key = js::get (state.project(), "sel").toString() + "|" + js::get (state.project(), "cur").toString();
    if (key != shownKey && getHeight() > 0)
    {
        shownKey = key;
        double lo = 60, hi = 60;
        bool any = false;
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
            {
                const double p = js::toNumber (n, "p");
                lo = any ? std::min (lo, p) : p;
                hi = any ? std::max (hi, p) : p;
                any = true;
            }
        const double mid = (lo + hi) / 2;
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())),
                                (HI - mid) * rowH - gridArea().getHeight() / 2.0);
    }
    repaint();
}

juce::var PianoRoll::channel() const { return model::chan (state.project(), js::get (state.project(), "sel")); }

juce::var PianoRoll::notes() const
{
    const auto ch = channel();
    if (! js::truthy (ch))
        return {};
    return js::get (model::cell (model::curPat (state.project()), js::get (ch, "id").toString()), "notes");
}

double PianoRoll::stepWidth() const
{
    const double len = js::toNumber (model::curPat (state.project()), "len");
    const double base = std::max (14.0, std::floor ((gridArea().getWidth() - 6) / std::max (1.0, len)));
    return juce::jlimit (4.0, 240.0, base * zoom);
}

int PianoRoll::noteAt (juce::Point<int> p) const
{
    const auto* ns = notes().getArray();
    if (ns == nullptr || ! gridArea().contains (p))
        return -1;
    const double s = stepAt (p.x);
    const int pitch = pitchAt (p.y);
    for (int i = ns->size(); --i >= 0;) // the topmost (last drawn) wins
    {
        const auto& n = ns->getReference (i);
        if (static_cast<int> (js::toNumber (n, "p")) == pitch && s >= js::toNumber (n, "s") && s < js::toNumber (n, "s") + js::toNumber (n, "l"))
            return i;
    }
    return -1;
}

void PianoRoll::setPlayPos (bool playing, double songPos, bool follow)
{
    const double l = playing ? model::localPos (state.project(), songPos) : -1;
    if (l == playPos)
        return;
    const auto area = gridArea();
    const auto column = [&] (double pos) { return juce::Rectangle<int> (static_cast<int> (KW + pos * stepWidth() - scrollX) - 2, 0, 6, getHeight()); };
    if (playPos >= 0)
        repaint (column (playPos));
    playPos = l;
    if (playPos < 0)
        return;
    const double x = playPos * stepWidth();
    if (follow && ! isMouseButtonDown() && (x < scrollX || x > scrollX + area.getWidth() - 30))
    {
        scrollX = std::max (0.0, x - 30);
        repaint();
        return;
    }
    repaint (column (playPos));
}

void PianoRoll::paint (juce::Graphics& g)
{
    const auto area = gridArea();
    const auto p = model::curPat (state.project());
    const double len = js::toNumber (p, "len"), SW = stepWidth();
    const auto ch = channel();

    // keys
    g.saveState();
    g.reduceClipRegion (getLocalBounds().withWidth (KW).withTrimmedBottom (VH));
    for (int n = HI; n >= LO; --n)
    {
        const int y = static_cast<int> ((HI - n) * rowH - scrollY);
        if (y > area.getBottom() || y + rowH < 0)
            continue;
        g.setColour (juce::Colour (0xffd8dce3));
        g.fillRect (0, y, KW, rowH);
        if (isBlack (n))
        {
            g.setColour (juce::Colour (0xff1a1d23));
            g.fillRoundedRectangle (0, static_cast<float> (y + 1), KW * .62f, static_cast<float> (rowH - 2), 2);
        }
        g.setColour (juce::Colour (0xffaab0bb));
        g.fillRect (0, y + rowH - 1, KW, 1);
        if (n % 12 == 0)
        {
            g.setColour (juce::Colour (0xff4a5160));
            g.setFont (font (Face::interSemiBold, 12));
            g.drawText (noteName (n), KW - 30, y, 28, rowH, juce::Justification::centredRight, false);
        }
    }
    g.restoreState();

    // grid background: rows, then step lines (bar, beat, step)
    g.saveState();
    g.reduceClipRegion (area);
    g.setColour (juce::Colour (0xff191c22));
    g.fillRect (area);
    for (int n = HI; n >= LO; --n)
    {
        const int y = static_cast<int> ((HI - n) * rowH - scrollY);
        if (y > area.getBottom() || y + rowH < 0)
            continue;
        g.setColour (isBlack (n) ? juce::Colour (0xff20242c) : juce::Colour (0xff282d36));
        g.fillRect (area.getX(), y, area.getWidth(), rowH);
        g.setColour (n % 12 == 0 ? juce::Colour (0xff3a4253) : juce::Colour (0xff1a1d23));
        g.fillRect (area.getX(), y + rowH - 1, area.getWidth(), 1);
    }
    for (int s = 0; s <= static_cast<int> (len); ++s)
    {
        const int x = static_cast<int> (KW + s * SW - scrollX);
        g.setColour (s % 16 == 0 ? juce::Colour (0xff5d6679) : s % 4 == 0 ? juce::Colour (0xff3b4252) : juce::Colour (0xff2a2f39));
        g.fillRect (x, area.getY(), 1, area.getHeight());
    }
    const auto drawNote = [&] (const juce::var& n, juce::Colour c, bool ghost)
    {
        const float x = static_cast<float> (KW + js::toNumber (n, "s") * SW - scrollX);
        const float y = static_cast<float> ((HI - js::toNumber (n, "p")) * rowH - scrollY);
        const float w = static_cast<float> (std::max (3.0, js::toNumber (n, "l") * SW));
        if (ghost)
        {
            g.setColour (juce::Colours::white.withAlpha (.07f));
            g.fillRoundedRectangle (x + 1, y + 1, w - 2, static_cast<float> (rowH - 2), 4);
            return;
        }
        const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
        const bool sel = isSelected (n);
        auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
        g.setColour ((sel && lf != nullptr ? lf->accent() : c).withAlpha (static_cast<float> (.55 + .45 * v)));
        g.fillRoundedRectangle (x + 1, y + 1, w - 2, static_cast<float> (rowH - 2), 4);
        if (sel) // selected notes turn the accent colour with a light outline (roll.js)
        {
            g.setColour (juce::Colour (0xffe9fffa));
            g.drawRoundedRectangle (x + 1.5f, y + 1.5f, w - 3, static_cast<float> (rowH - 3), 4, 1.5f);
        }
        g.setColour (juce::Colours::white.withAlpha (.28f));
        g.fillRect (x + 4, y + 2, std::max (0.0f, w - 8), 1.0f);
        if (w > 12)
        {
            g.setColour (juce::Colours::black.withAlpha (.35f));
            g.fillRect (x + w - 6, y + 4, 2.0f, static_cast<float> (rowH - 8));
        }
        if (w > 36)
        {
            g.setColour (juce::Colour (0xd910131a));
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (noteName (static_cast<int> (js::toNumber (n, "p"))), juce::Rectangle<float> (x + 6, y, w - 8, static_cast<float> (rowH)), juce::Justification::centredLeft, false);
        }
    };
    if (js::truthy (ch))
    {
        // the other channels' notes, faintly
        if (auto* chans = js::get (state.project(), "channels").getArray())
            for (auto& o : *chans)
                if (! js::looseEquals (js::get (o, "id"), js::get (ch, "id")))
                    if (auto* ns = js::get (js::get (js::get (p, "data"), js::get (o, "id").toString()), "notes").getArray())
                        for (auto& n : *ns)
                            drawNote (n, {}, true);
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
                drawNote (n, hex (js::get (ch, "color").toString()), false);
        if (notes().size() == 0 && ! boxSelecting)
            drawEmptyHint (g, area, "Click to add a note, drag to move or stretch it, right-click (or right-drag) to delete");
    }
    else
    {
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 14));
        g.drawText ("Pick a channel in the channel rack", area, juce::Justification::centred, false);
    }
    if (boxSelecting)
    {
        const auto r = juce::Rectangle<int> (boxStart, boxEnd).toFloat();
        g.setColour (juce::Colour (0x335fd6bd));
        g.fillRect (r);
        g.setColour (juce::Colour (0xaa5fd6bd));
        g.drawRect (r, 1);
    }
    if (playPos >= 0)
    {
        const float x = static_cast<float> (KW + playPos * SW - scrollX);
        g.setColour (juce::Colours::white.withAlpha (.9f));
        g.fillRect (x, static_cast<float> (area.getY()), 1.5f, static_cast<float> (area.getHeight()));
    }
    g.restoreState();

    // velocity lane
    const auto va = velArea();
    g.setColour (juce::Colour (0xff15181d));
    g.fillRect (va);
    g.setColour (colours::line);
    g.drawHorizontalLine (va.getY(), static_cast<float> (va.getX()), static_cast<float> (va.getRight()));
    g.setColour (colours::dim);
    g.setFont (font (Face::interSemiBold, 11));
    g.drawText ("Velocity", getLocalBounds().removeFromBottom (VH).withWidth (KW).reduced (6), juce::Justification::topLeft, false);
    if (js::truthy (ch))
        if (auto* ns = notes().getArray())
        {
            g.saveState();
            g.reduceClipRegion (va);
            const auto c = hex (js::get (ch, "color").toString());
            for (auto& n : *ns)
            {
                const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
                const float x = static_cast<float> (KW + js::toNumber (n, "s") * SW - scrollX);
                const float h = static_cast<float> (v * (VH - 12));
                g.setColour (c);
                g.fillRect (x + 1, static_cast<float> (va.getBottom()) - h - 2, 3.0f, h);
                g.fillEllipse (x - 1, static_cast<float> (va.getBottom()) - h - 5, 7, 7);
            }
            g.restoreState();
        }
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        panFrom = e.position.toDouble();
        panScroll = { scrollX, scrollY };
        glide.stop();
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }
    const auto pos = e.getPosition();
    const auto ch = channel();
    if (! js::truthy (ch))
        return;
    if (pos.x < KW && pos.y < gridArea().getBottom())
    {
        if (onAudition) // a key: hear the note
            onAudition (ch, pitchAt (pos.y));
        return;
    }
    if (velArea().contains (pos))
    {
        state.beginGesture();
        drag = {};
        drag.velocity = true;
        mouseDrag (e);
        return;
    }
    if (! gridArea().contains (pos))
        return;
    auto ns = notes();
    auto* arr = ns.getArray();
    const int hit = noteAt (pos);
    pruneSelection();
    if (e.mods.isCommandDown() && ! e.mods.isPopupMenu())
    {
        // Ctrl-click a note adds or removes it; Ctrl-drag draws a box (Ctrl+Shift adds to the selection)
        if (hit >= 0)
        {
            const auto n = arr->getReference (hit);
            if (isSelected (n))
                selection.removeFirstMatchingValue (n);
            else
                selection.add (n);
            repaint();
            return;
        }
        boxSelecting = true;
        boxAdd = e.mods.isShiftDown();
        boxStart = boxEnd = pos;
        return;
    }
    state.commit();
    if (e.mods.isPopupMenu())
    {
        if (hit >= 0)
            arr->remove (hit);
        drag = {};
        drag.erase = true;
        state.changed();
        repaint();
        return;
    }
    const double len = js::toNumber (model::curPat (state.project()), "len");
    drag = {};
    if (hit < 0)
    {
        // a new note: snapped to the step (Alt: 1/8 step), the last length used
        const double sn = e.mods.isAltDown() ? FREE : 1.0;
        const double s = q8 (std::floor (stepAt (pos.x) / sn) * sn);
        const int p = pitchAt (pos.y);
        if (s < 0 || s >= len || p < LO || p > HI)
            return;
        auto n = js::object();
        js::set (n, "p", static_cast<double> (p));
        js::set (n, "s", s);
        js::set (n, "l", std::min (lastLen, len - s));
        js::set (n, "v", .8);
        arr->add (n);
        drag.index = arr->size() - 1;
    }
    else
    {
        drag.index = hit;
        const auto& n = arr->getReference (hit);
        const double endX = KW + (js::toNumber (n, "s") + js::toNumber (n, "l")) * stepWidth() - scrollX;
        drag.resize = pos.x > endX - std::min (8.0, js::toNumber (n, "l") * stepWidth() / 3);
    }
    const auto& n = arr->getReference (drag.index);
    // the note joins (or starts) the selection; the whole selection moves with it
    if (! isSelected (n))
    {
        selection.clear();
        selection.add (n);
    }
    group.clear();
    for (auto& x : selection)
        group.emplace_back (x, js::toNumber (x, "s"), static_cast<int> (js::toNumber (x, "p")));
    drag.s0 = js::toNumber (n, "s");
    drag.l0 = js::toNumber (n, "l");
    drag.p0 = static_cast<int> (js::toNumber (n, "p"));
    drag.x0 = pos.x;
    drag.y0 = pos.y;
    state.changed();
    repaint();
    if (onAudition)
        onAudition (ch, drag.p0);
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (panFrom.x >= 0)
    {
        const auto d = e.position.toDouble() - panFrom;
        scrollX = std::max (0.0, panScroll.x - d.x);
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), panScroll.y - d.y);
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        repaint();
        return;
    }
    const auto pos = e.getPosition();
    if (boxSelecting)
    {
        boxEnd = pos;
        repaint();
        return;
    }
    auto ns = notes();
    auto* arr = ns.getArray();
    if (arr == nullptr)
        return;
    if (drag.velocity)
    {
        // set the velocity of the notes under the mouse (by their start)
        const double s = stepAt (pos.x);
        const double v = juce::jlimit (.05, 1.0, (velArea().getBottom() - 2 - pos.y) / static_cast<double> (VH - 12));
        for (auto& n : *arr)
            if (std::abs (js::toNumber (n, "s") - s) < .5)
                js::set (n, "v", std::round (v * 100) / 100);
        state.changed();
        repaint();
        return;
    }
    if (drag.erase)
    {
        if (const int hit = noteAt (pos); hit >= 0)
        {
            arr->remove (hit);
            state.changed();
            repaint();
        }
        return;
    }
    if (drag.index < 0 || drag.index >= arr->size())
        return;
    auto n = arr->getReference (drag.index);
    const double len = js::toNumber (model::curPat (state.project()), "len");
    const double sn = e.mods.isAltDown() ? FREE : 1.0;
    const double ds = (pos.x - drag.x0) / stepWidth();
    if (drag.resize)
    {
        const double end = q8 (std::round ((drag.s0 + drag.l0 + ds) / sn) * sn);
        const double l = juce::jlimit (FREE, len - drag.s0, end - drag.s0);
        js::set (n, "l", l);
        lastLen = l;
    }
    else
    {
        const double s = juce::jlimit (0.0, len - drag.l0, q8 (std::round ((drag.s0 + ds) / sn) * sn));
        const int p = juce::jlimit (LO, HI, drag.p0 - static_cast<int> (std::round ((pos.y - drag.y0) / static_cast<double> (rowH))));
        if (p != static_cast<int> (js::toNumber (n, "p")) && onAudition)
            onAudition (channel(), p);
        // move the group by the same amount, kept inside the pattern and the key range
        const double dS = s - drag.s0;
        const int dP = p - drag.p0;
        for (auto& [x, s0, p0] : group)
        {
            js::set (x, "s", juce::jlimit (0.0, std::max (0.0, len - js::toNumber (x, "l")), s0 + dS));
            js::set (x, "p", static_cast<double> (juce::jlimit (LO, HI, p0 + dP)));
        }
        js::set (n, "s", s);
        js::set (n, "p", static_cast<double> (p));
    }
    state.changed();
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    if (panFrom.x >= 0)
    {
        panFrom = { -1, -1 };
        setMouseCursor (juce::MouseCursor::NormalCursor);
        glide.scrollBy = [this] (double dx, double dy)
        {
            scrollX = std::max (0.0, scrollX + dx);
            scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), scrollY + dy);
            repaint();
        };
        glide.release (juce::Time::getMillisecondCounterHiRes());
        return;
    }
    if (boxSelecting)
    {
        boxSelecting = false;
        if (! boxAdd)
            selection.clear();
        const auto r = juce::Rectangle<int> (boxStart, boxEnd);
        const double s0 = stepAt (r.getX()), s1 = stepAt (r.getRight());
        const int p0 = pitchAt (r.getBottom()), p1 = pitchAt (r.getY());
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
            {
                const double s = js::toNumber (n, "s"), l = js::toNumber (n, "l");
                const int p = static_cast<int> (js::toNumber (n, "p"));
                if (s < s1 && s + l > s0 && p >= p0 && p <= p1 && ! isSelected (n))
                    selection.add (n);
            }
        repaint();
        return;
    }
    if (drag.velocity)
        state.endGesture();
    drag = {};
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    // the cursor says what a drag will do: stretch at a note's end, move on its body, draw elsewhere
    auto pointer = juce::MouseCursor::NormalCursor;
    if (gridArea().contains (e.getPosition()))
        if (const int hit = noteAt (e.getPosition()); hit >= 0)
        {
            const auto n = notes()[hit];
            const double endX = KW + (js::toNumber (n, "s") + js::toNumber (n, "l")) * stepWidth() - scrollX;
            pointer = e.x > endX - std::min (8.0, js::toNumber (n, "l") * stepWidth() / 3) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor;
        }
    setMouseCursor (pointer);
    if (onHint && gridArea().contains (e.getPosition()))
        onHint ("Click to add a note, drag to move it, drag its end to change its length, right-click to erase. Alt places it off the grid.");
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double d = w.deltaY * 120;
    if (e.mods.isCtrlDown())
    {
        // zoom at the mouse
        const double s = stepAt (e.x);
        zoom = juce::jlimit (.35, 16.0, zoom * (d > 0 ? 1.15 : 1 / 1.15));
        scrollX = std::max (0.0, s * stepWidth() - (e.x - KW));
    }
    else if (e.mods.isAltDown())
        rowH = juce::jlimit (8, 40, rowH + (d > 0 ? 2 : -2));
    else if (e.mods.isShiftDown())
        scrollX = std::max (0.0, scrollX - d);
    else
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), scrollY - d);
    repaint();
}
bool PianoRoll::isSelected (const juce::var& n) const
{
    for (auto& x : selection)
        if (x.getDynamicObject() == n.getDynamicObject())
            return true;
    return false;
}

void PianoRoll::pruneSelection()
{
    // notes that are no longer in the pattern (after an undo, another channel) leave the selection
    const auto* ns = notes().getArray();
    for (int i = selection.size(); --i >= 0;)
    {
        bool found = false;
        if (ns != nullptr)
            for (auto& n : *ns)
                found = found || n.getDynamicObject() == selection.getReference (i).getDynamicObject();
        if (! found)
            selection.remove (i);
    }
}

bool PianoRoll::handleKey (const juce::KeyPress& key, juce::juce_wchar letter)
{
    auto* ns = notes().getArray();
    if (ns == nullptr)
        return false;
    pruneSelection();
    const auto mods = key.getModifiers();
    const bool ctrl = mods.isCommandDown();
    const double len = js::toNumber (model::curPat (state.project()), "len");
    {
        // Home / End: to the start or the end; Page Up / Down: a screen up or down (roll.js keys)
        const double maxY = std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight()));
        const double page = gridArea().getHeight() * .9;
        if (key.isKeyCode (juce::KeyPress::homeKey)) { scrollX = 0; repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::endKey)) { scrollX = std::max (0.0, len * stepWidth() - gridArea().getWidth() * .8); repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::pageUpKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY - page); repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::pageDownKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY + page); repaint(); return true; }
    }
    const auto changed = [this] { state.changed(); repaint(); };
    if (ctrl && letter == 'a')
    {
        selection.clear();
        for (auto& n : *ns)
            selection.add (n);
        repaint();
        return true;
    }
    if (ctrl && letter == 'q')
    {
        applyTool ([] (auto& t, double len) {
            for (auto& n : t) js::set (n, "s", q8 (juce::jlimit (0.0, len - std::min (js::toNumber (n, "l"), len), std::round (js::toNumber (n, "s"))))); });
        return true;
    }
    if (ctrl && letter == 'd')
    {
        selection.clear();
        repaint();
        return true;
    }
    if (selection.isEmpty() && ! (ctrl && letter == 'v'))
        return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey || (ctrl && letter == 'x'))
    {
        state.commit();
        if (ctrl)
            clipboard = selection;
        for (auto& n : selection)
            ns->removeFirstMatchingValue (n);
        selection.clear();
        changed();
        return true;
    }
    if (ctrl && letter == 'c')
    {
        clipboard.clear();
        for (auto& n : selection)
            clipboard.add (js::deepCopy (n));
        return true;
    }
    if (ctrl && letter == 'v')
    {
        // paste back where they came from (onto the selected channel)
        if (clipboard.isEmpty())
            return true;
        state.commit();
        selection.clear();
        for (auto& n : clipboard)
        {
            auto copy = js::deepCopy (n);
            ns->add (copy);
            selection.add (copy);
        }
        changed();
        return true;
    }
    if (ctrl && letter == 'b')
    {
        // duplicate right after the selection, rounded up to the beat
        double a = 1e9, b = 0;
        for (auto& n : selection)
        {
            a = std::min (a, js::toNumber (n, "s"));
            b = std::max (b, js::toNumber (n, "s") + js::toNumber (n, "l"));
        }
        const double shift = std::ceil ((b - a) / 4) * 4;
        state.commit();
        juce::Array<juce::var> copies;
        for (auto& n : selection)
            if (js::toNumber (n, "s") + shift < len)
            {
                auto copy = js::deepCopy (n);
                js::set (copy, "s", js::toNumber (n, "s") + shift);
                ns->add (copy);
                copies.add (copy);
            }
        selection = copies;
        changed();
        return true;
    }
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        // arrows nudge: up/down a semitone (Shift an octave), left/right a step (Shift a beat)
        state.beginGesture();
        const bool vertical = code == juce::KeyPress::upKey || code == juce::KeyPress::downKey;
        const double d = (code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey ? 1 : -1) * (mods.isShiftDown() ? (vertical ? 12 : 4) : 1);
        for (auto& n : selection)
        {
            if (vertical)
                js::set (n, "p", juce::jlimit (static_cast<double> (LO), static_cast<double> (HI), js::toNumber (n, "p") + d));
            else
                js::set (n, "s", juce::jlimit (0.0, std::max (0.0, len - js::toNumber (n, "l")), js::toNumber (n, "s") + d));
        }
        state.endGesture();
        changed();
        if (vertical && onAudition)
            onAudition (channel(), static_cast<int> (js::toNumber (selection.getFirst(), "p")));
        return true;
    }
    return false;
}
} // namespace bb::ui
