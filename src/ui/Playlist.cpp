#include "ui/Playlist.h"

#include "model/JsValue.h"
#include "model/Project.h"

namespace bb::ui
{
namespace
{
const juce::Colour pcol[] = { juce::Colour (0xfff0717d), juce::Colour (0xff5fd6bd), juce::Colour (0xff8193f5), juce::Colour (0xfff3a65f),
                              juce::Colour (0xffcf86ec), juce::Colour (0xffe9cf6a), juce::Colour (0xff6fd3e2), juce::Colour (0xfff08fb5) }; // B.PCOL
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }

juce::Colour patternColour (const juce::var& S, const juce::var& p)
{
    if (js::get (p, "color").isString())
        return hex (js::get (p, "color").toString());
    const auto* pats = js::get (S, "patterns").getArray();
    const int i = pats != nullptr ? std::max (0, pats->indexOf (p)) : 0;
    return pcol[i % 8]; // B.pcol
}
} // namespace

Playlist::Playlist (model::ProjectState& st) : state (st) { startTimerHz (30); }

void Playlist::timerCallback()
{
    // the playhead moves while playing in Song mode
    const double ph = playheadStep ? playheadStep() : -1;
    if (ph != lastPlayhead)
    {
        lastPlayhead = ph;
        repaint();
    }
}

juce::Rectangle<float> Playlist::clipRect (const juce::var& k) const
{
    const double sw = stepWidth();
    return { static_cast<float> (TLW + js::toNumber (k, "s") * sw + 1 - scrollX), static_cast<float> (RU + js::toNumber (k, "t") * trackH + 3 - scrollY),
             static_cast<float> (std::max (3.0, model::clipLen (state.project(), k) * sw - 2)), static_cast<float> (trackH - 6) };
}

int Playlist::clipAt (juce::Point<int> p, bool* onRightEdge) const
{
    const auto* clips = js::get (state.project(), "clips").getArray();
    if (clips == nullptr)
        return -1;
    for (int i = clips->size(); --i >= 0;)
    {
        const auto r = clipRect (clips->getReference (i));
        if (r.contains (p.toFloat()))
        {
            if (onRightEdge != nullptr)
                *onRightEdge = p.x > r.getRight() - std::min (8.0f, r.getWidth() / 3);
            return i;
        }
    }
    return -1;
}

void Playlist::paint (juce::Graphics& g)
{
    const auto& S = state.project();
    const double BW = barWidth(), sw = stepWidth();
    const int bars = static_cast<int> (js::toNumber (S, "bars") > 0 ? js::toNumber (S, "bars") : model::songLen (S) / 16);
    const auto* tracks = js::get (S, "tracks").getArray();
    const int nTracks = tracks != nullptr ? tracks->size() : 0;
    const auto area = getLocalBounds().withTrimmedLeft (TLW).withTrimmedTop (RU);

    g.fillAll (juce::Colour (0xff1b1e24));
    // rows and lines (drawBg)
    g.saveState();
    g.reduceClipRegion (area);
    for (int t = 0; t < nTracks; ++t)
    {
        const int y = static_cast<int> (RU + t * trackH - scrollY);
        g.setColour (t % 2 ? juce::Colour (0xff242932) : juce::Colour (0xff272c36));
        g.fillRect (area.getX(), y, area.getWidth(), trackH);
        g.setColour (juce::Colour (0xff1d2128));
        g.fillRect (area.getX(), y + trackH - 1, area.getWidth(), 1);
    }
    for (int b = 0; b <= bars; ++b)
    {
        const double x = TLW + b * BW - scrollX;
        if (x > getWidth() + BW || x < TLW - BW)
            continue;
        if (sw >= 12)
            for (int q = 1; q < 16; ++q)
                if (q % 4)
                {
                    g.setColour (juce::Colour (0xff252a32));
                    g.fillRect (static_cast<float> (x + q * sw), static_cast<float> (RU), 1.0f, static_cast<float> (getHeight()));
                }
        if (BW >= 32)
            for (int q = 1; q < 4; ++q)
            {
                g.setColour (juce::Colour (0xff2b303a));
                g.fillRect (static_cast<float> (x + q * BW / 4), static_cast<float> (RU), 1.0f, static_cast<float> (getHeight()));
            }
        g.setColour (b % 4 == 0 ? juce::Colour (0xff4a5265) : juce::Colour (0xff323846));
        g.fillRect (static_cast<float> (x), static_cast<float> (RU), 1.0f, static_cast<float> (getHeight()));
    }

    // clips (drawClip): body at .24, a 17 px header with the name, mini events, the current pattern outlined
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
        {
            const auto p = model::pat (S, js::get (k, "p"));
            if (! js::truthy (p))
                continue; // audio clips come with the vocal studio
            const auto r = clipRect (k);
            if (r.getRight() < TLW || r.getX() > getWidth())
                continue;
            const auto col = patternColour (S, p);
            const int t = static_cast<int> (js::toNumber (k, "t"));
            const bool muted = tracks != nullptr && t < nTracks && js::truthy (js::get (tracks->getReference (t), "mute"));
            const float a = muted ? .35f : 1.0f;
            g.setColour (col.withAlpha (.24f * a));
            g.fillRoundedRectangle (r, 5);
            g.setColour (col.withAlpha (a));
            g.fillRoundedRectangle (r.withHeight (17), 5);
            g.fillRect (r.withTrimmedTop (9).withHeight (8));
            g.saveState();
            g.reduceClipRegion (r.toNearestInt());
            const double plen = js::toNumber (p, "len"), L = model::clipLen (S, k), off = js::toNumber (k, "off") > 0 ? js::toNumber (k, "off") : 0;
            g.setColour (juce::Colour (0xff10131a).withAlpha (a));
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (js::get (p, "name").toString() + (L != plen || off != 0 ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7")) : juce::String()),
                        r.withTrimmedLeft (6).withHeight (17), juce::Justification::centredLeft, false);
            // events: one row per channel that plays in the pattern, steps as blocks, notes as bars
            const auto data = js::get (p, "data");
            if (auto* obj = data.getDynamicObject())
            {
                const int rows = obj->getProperties().size();
                const float rh = std::min (5.0f, (r.getHeight() - 22) / std::max (rows, 1)), bh = std::max (rh - 1, 1.0f);
                int j = 0;
                for (auto& cell : obj->getProperties())
                {
                    const auto ch = model::chan (S, cell.name.toString());
                    const auto c = js::truthy (ch) ? hex (js::get (ch, "color").toString()) : colours::dim;
                    g.setColour (c.withAlpha (a));
                    const float y = r.getY() + 20 + j * rh;
                    for (double i = 0; i < L; ++i)
                    {
                        const int lc = static_cast<int> (std::fmod (off + i, plen));
                        const float xx = static_cast<float> (r.getX() + i * sw);
                        if (lc == 0 && i > 0)
                        {
                            g.setColour (juce::Colours::white.withAlpha (.22f));
                            g.fillRect (xx - 1, r.getY() + 18, 1.0f, r.getHeight() - 18);
                            g.setColour (c.withAlpha (a));
                        }
                        if (const auto* steps = js::get (cell.value, "steps").getArray(); steps != nullptr && lc < steps->size() && js::toNumber (steps->getReference (lc)) != 0)
                            g.fillRect (xx, y, std::max (2.0f, static_cast<float> (sw) - 1), bh);
                    }
                    if (const auto* notes = js::get (cell.value, "notes").getArray())
                        for (double rep = -off; rep < L; rep += plen)
                            for (auto& n : *notes)
                            {
                                const double s = rep + js::toNumber (n, "s");
                                if (s >= 0 && s < L)
                                    g.fillRect (static_cast<float> (r.getX() + s * sw), y, std::max (2.0f, static_cast<float> (std::min (js::toNumber (n, "l"), L - s) * sw - 1)), bh);
                            }
                    ++j;
                }
            }
            g.restoreState();
            if (isSelected (k))
            {
                auto* lfs = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
                g.setColour (lfs != nullptr ? lfs->accent() : juce::Colour (0xff5fd6bd));
                g.drawRoundedRectangle (r.reduced (.75f), 5, 2.0f);
            }
            else if (js::looseEquals (js::get (k, "p"), js::get (S, "cur")))
            {
                g.setColour (juce::Colours::white.withAlpha (.85f));
                g.drawRoundedRectangle (r.reduced (.75f), 5, 1.5f);
            }
        }
    // the playhead
    if (lastPlayhead >= 0 && js::get (S, "mode").toString() == "song")
    {
        const float x = static_cast<float> (TLW + lastPlayhead * sw - scrollX);
        g.setColour (juce::Colours::white.withAlpha (.9f));
        g.fillRect (x, static_cast<float> (RU), 1.5f, static_cast<float> (getHeight()));
    }
    if (boxSelecting)
    {
        const auto r = juce::Rectangle<int> (boxStart, boxEnd).toFloat();
        g.setColour (juce::Colour (0x335fd6bd));
        g.fillRect (r);
        g.setColour (juce::Colour (0xaa5fd6bd));
        g.drawRect (r, 1);
    }
    g.restoreState();

    // track names (the left column)
    g.setColour (juce::Colour (0xff20242c));
    g.fillRect (0, RU, TLW, getHeight());
    g.setFont (font (Face::interMedium, 13));
    for (int t = 0; t < nTracks; ++t)
    {
        const int y = static_cast<int> (RU + t * trackH - scrollY);
        if (y + trackH < RU)
            continue;
        const auto& tr = tracks->getReference (t);
        g.setColour (js::truthy (js::get (tr, "mute")) ? colours::dim.withAlpha (.5f) : colours::ink);
        g.drawText (js::get (tr, "name").toString(), juce::Rectangle<int> (12, y, TLW - 16, trackH), juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xff1d2128));
        g.fillRect (0, y + trackH - 1, TLW, 1);
    }
    g.setColour (juce::Colour (0xff111418));
    g.fillRect (TLW - 1, RU, 1, getHeight());

    // the ruler
    g.setColour (juce::Colour (0xff1a1e25));
    g.fillRect (0, 0, getWidth(), RU);
    const int every = BW >= 28 ? 1 : BW >= 14 ? 4 : BW >= 7 ? 8 : 16;
    g.setFont (font (Face::interMedium, 13));
    for (int b = 0; b <= bars; ++b)
    {
        const float x = static_cast<float> (TLW + b * BW - scrollX);
        if (x < TLW - 1 || x > getWidth())
            continue;
        g.setColour (b % 4 == 0 ? juce::Colour (0xff4a5265) : juce::Colour (0xff323846));
        g.fillRect (x, b % 4 == 0 ? 8.0f : 15.0f, 1.0f, b % 4 == 0 ? RU - 8.0f : RU - 15.0f);
        if (b < bars && b % every == 0)
        {
            g.setColour (b % 4 == 0 ? juce::Colour (0xffc9ced8) : juce::Colour (0xff7d8596));
            g.drawText (juce::String (b + 1), static_cast<int> (x) + 5, 4, 40, 18, juce::Justification::centredLeft, false);
        }
    }
    auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
    const float sxm = static_cast<float> (TLW + js::toNumber (S, "start") * BW - scrollX);
    juce::Path tri;
    tri.addTriangle (sxm, RU - 11.0f, sxm + 11, RU - 11.0f, sxm, static_cast<float> (RU));
    g.setColour (lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd));
    g.fillPath (tri);
    g.setColour (juce::Colour (0xff111418));
    g.fillRect (0, RU - 1, getWidth(), 1);
}

void Playlist::mouseDown (const juce::MouseEvent& e)
{
    auto& S = state.project();
    const auto pos = e.getPosition();
    if (pos.y < RU && pos.x >= TLW)
    {
        // the ruler: the start marker goes to the bar (Alt: the step)
        state.commit();
        const double s = std::max (0.0, stepAt (pos.x));
        js::set (S, "start", e.mods.isAltDown() ? s / 16 : std::floor (s / 16));
        state.changed();
        repaint();
        return;
    }
    if (pos.x < TLW || pos.y < RU)
        return;
    auto* clips = js::get (S, "clips").getArray();
    bool edge = false;
    const int hit = clipAt (pos, &edge);
    prune();
    if (e.mods.isCommandDown() && ! e.mods.isPopupMenu())
    {
        if (hit >= 0)
        {
            const auto k = clips->getReference (hit);
            if (isSelected (k))
                selection.removeFirstMatchingValue (k);
            else
                selection.add (k);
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
            clips->remove (hit);
        state.changed();
        repaint();
        return;
    }
    drag = {};
    drag.start = pos;
    if (hit < 0)
    {
        // place the current pattern at the bar (Alt: the step) on this track
        const int t = trackAt (pos.y);
        const auto* tracks = js::get (S, "tracks").getArray();
        if (tracks == nullptr || t < 0 || t >= tracks->size())
            return;
        const double s = e.mods.isAltDown() ? std::floor (stepAt (pos.x)) : std::floor (stepAt (pos.x) / 16) * 16;
        auto k = js::object();
        js::set (k, "t", static_cast<double> (t));
        js::set (k, "s", std::max (0.0, s));
        js::set (k, "p", js::get (S, "cur"));
        clips->add (k);
        drag.index = clips->size() - 1;
        state.changed();
    }
    else
    {
        drag.index = hit;
        drag.resize = edge;
        const auto& k = clips->getReference (hit);
        js::set (S, "cur", js::get (k, "p")); // clicking a clip picks its pattern (pickPattern)
        state.changed();
    }
    const auto& k = clips->getReference (drag.index);
    if (! isSelected (k))
    {
        selection.clear();
        selection.add (k);
    }
    group.clear();
    for (auto& x : selection)
        group.emplace_back (x, js::toNumber (x, "s"), static_cast<int> (js::toNumber (x, "t")));
    drag.s0 = js::toNumber (k, "s");
    drag.t0 = static_cast<int> (js::toNumber (k, "t"));
    drag.l0 = model::clipLen (S, k);
    repaint();
}

void Playlist::mouseDrag (const juce::MouseEvent& e)
{
    if (boxSelecting)
    {
        boxEnd = e.getPosition();
        repaint();
        return;
    }
    auto* clips = js::get (state.project(), "clips").getArray();
    if (drag.index < 0 || clips == nullptr || drag.index >= clips->size())
        return;
    auto k = clips->getReference (drag.index);
    const double unit = e.mods.isAltDown() ? 1 : 16; // bars, or steps with Alt
    const double ds = (e.x - drag.start.x) / stepWidth();
    if (drag.resize)
    {
        // trim, or drag past the end to repeat the pattern
        const double l = std::max (unit, std::round ((drag.l0 + ds) / unit) * unit);
        js::set (k, "len", l);
    }
    else
    {
        const auto* tracks = js::get (state.project(), "tracks").getArray();
        const double s = std::max (0.0, std::round ((drag.s0 + ds) / unit) * unit);
        const int t = juce::jlimit (0, tracks->size() - 1, drag.t0 + static_cast<int> (std::round ((e.y - drag.start.y) / static_cast<double> (trackH))));
        for (auto& [x, s0, t0] : group) // the selection moves together
        {
            js::set (x, "s", std::max (0.0, s0 + (s - drag.s0)));
            js::set (x, "t", static_cast<double> (juce::jlimit (0, tracks->size() - 1, t0 + (t - drag.t0))));
        }
        js::set (k, "s", s);
        js::set (k, "t", static_cast<double> (t));
    }
    state.changed();
    repaint();
}

void Playlist::mouseUp (const juce::MouseEvent&)
{
    if (boxSelecting)
    {
        boxSelecting = false;
        if (! boxAdd)
            selection.clear();
        const auto box = juce::Rectangle<int> (boxStart, boxEnd).toFloat();
        if (auto* clips = js::get (state.project(), "clips").getArray())
            for (auto& k : *clips)
                if (clipRect (k).intersects (box) && ! isSelected (k))
                    selection.add (k);
        repaint();
    }
    drag = {};
}

bool Playlist::isSelected (const juce::var& k) const
{
    for (auto& x : selection)
        if (x.getDynamicObject() == k.getDynamicObject())
            return true;
    return false;
}

void Playlist::prune()
{
    const auto* clips = js::get (state.project(), "clips").getArray();
    for (int i = selection.size(); --i >= 0;)
    {
        bool found = false;
        if (clips != nullptr)
            for (auto& k : *clips)
                found = found || k.getDynamicObject() == selection.getReference (i).getDynamicObject();
        if (! found)
            selection.remove (i);
    }
}

bool Playlist::handleKey (const juce::KeyPress& key, juce::juce_wchar letter)
{
    auto* clips = js::get (state.project(), "clips").getArray();
    if (clips == nullptr)
        return false;
    prune();
    const bool ctrl = key.getModifiers().isCommandDown();
    const auto done = [this] { state.changed(); repaint(); };
    if (ctrl && letter == 'a')
    {
        selection.clear();
        for (auto& k : *clips)
            selection.add (k);
        repaint();
        return true;
    }
    if (ctrl && letter == 'd')
    {
        selection.clear();
        repaint();
        return true;
    }
    if (ctrl && letter == 'v')
    {
        // paste at the start marker, keeping the clips' spacing and tracks (list.js pasteClips)
        if (clipboard.isEmpty())
            return true;
        double first = 1e9;
        for (auto& k : clipboard)
            first = std::min (first, js::toNumber (k, "s"));
        const double at = js::toNumber (state.project(), "start") * 16;
        state.commit();
        selection.clear();
        for (auto& k : clipboard)
        {
            auto copy = js::deepCopy (k);
            js::set (copy, "s", at + js::toNumber (k, "s") - first);
            clips->add (copy);
            selection.add (copy);
        }
        done();
        return true;
    }
    if (selection.isEmpty())
        return false;
    if (ctrl && (letter == 'c' || letter == 'x'))
    {
        clipboard.clear();
        for (auto& k : selection)
            clipboard.add (js::deepCopy (k));
        if (letter == 'c')
            return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey || (ctrl && letter == 'x'))
    {
        state.commit();
        for (auto& k : selection)
            clips->removeFirstMatchingValue (k);
        selection.clear();
        done();
        return true;
    }
    if (ctrl && letter == 'b')
    {
        // duplicate right after the selection, rounded up to the bar
        double a = 1e9, b = 0;
        for (auto& k : selection)
        {
            a = std::min (a, js::toNumber (k, "s"));
            b = std::max (b, js::toNumber (k, "s") + model::clipLen (state.project(), k));
        }
        const double shift = std::ceil ((b - a) / 16) * 16;
        state.commit();
        juce::Array<juce::var> copies;
        for (auto& k : selection)
        {
            auto copy = js::deepCopy (k);
            js::set (copy, "s", js::toNumber (k, "s") + shift);
            clips->add (copy);
            copies.add (copy);
        }
        selection = copies;
        done();
        return true;
    }
    return false;
}

void Playlist::mouseMove (const juce::MouseEvent& e)
{
    bool edge = false;
    const int hit = clipAt (e.getPosition(), &edge);
    setMouseCursor (hit >= 0 && edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (onHint)
        onHint (e.y < RU ? juce::String ("Click the ruler to move the start marker (Alt: to the step)")
                         : juce::String ("Click to place the current pattern, drag to move it, drag its right edge to trim or repeat it, right-click to delete. Alt ignores the bar grid."));
}

void Playlist::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double d = w.deltaY * 120;
    if (e.mods.isCtrlDown())
    {
        const double s = stepAt (e.x);
        zoom = juce::jlimit (.125, 8.0, zoom * (d > 0 ? 1.15 : 1 / 1.15));
        scrollX = std::max (0.0, s * stepWidth() - (e.x - TLW));
    }
    else if (e.mods.isAltDown())
        trackH = juce::jlimit (28, 140, trackH + (d > 0 ? 4 : -4));
    else if (e.mods.isShiftDown())
        scrollX = std::max (0.0, scrollX - d);
    else
    {
        const auto* tracks = js::get (state.project(), "tracks").getArray();
        const double content = RU + (tracks != nullptr ? tracks->size() : 0) * trackH;
        scrollY = juce::jlimit (0.0, std::max (0.0, content - getHeight()), scrollY - d);
    }
    repaint();
}
} // namespace bb::ui
