#include "ui/ChannelRack.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }

// rack.js: .row columns 14px led, 24px pan, 24px vol, 28px insert, 150px name, then steps; gap 7.
constexpr int padX = 12, gap = 7, ledW = 14, knobW = 24, insW = 28, nameW = 150;
constexpr int stepsX = padX + ledW + gap + knobW + gap + knobW + gap + insW + gap + nameW + gap;
// stepW: 24 px cells, 3 px apart, 4 px more between groups of four
int stepX (int s) { return stepsX + s * 27 + (s / 4) * 4; }
} // namespace

ChannelRack::ChannelRack (model::ProjectState& st) : state (st)
{
    prevPat.setTooltip ("Previous pattern");
    nextPat.setTooltip ("Next pattern");
    patName.setTooltip ("The pattern being edited");
    newPat.setTooltip ("New empty pattern");
    addChannel.setTooltip ("Add a channel: pick a sound by category");
    prevPat.onClick = [this] { changePattern (-1); };
    nextPat.onClick = [this] { changePattern (1); };
    newPat.onClick = [this] { newPattern(); };
    addChannel.onClick = [this] { addChannelMenu(); };
    for (auto* b : { &prevPat, &nextPat, &patName, &newPat, &addChannel })
        addAndMakeVisible (b);
    refresh();
}

juce::var ChannelRack::pattern() const { return model::curPat (state.project()); }

void ChannelRack::refresh()
{
    patName.setButtonText (js::get (pattern(), "name").toString());
    rebuildRows();
    resized();
    repaint();
}

void ChannelRack::rebuildRows()
{
    const auto* channels = js::get (state.project(), "channels").getArray();
    const int n = channels != nullptr ? channels->size() : 0;
    // keep the knobs of existing rows (so a drag in progress survives a refresh)
    std::vector<Row> next;
    for (int i = 0; i < n; ++i)
    {
        const auto& c = channels->getReference (i);
        const auto id = js::get (c, "id").toString();
        auto it = std::find_if (rows.begin(), rows.end(), [&id] (const Row& r) { return r.id == id; });
        Row r;
        if (it != rows.end())
            r = std::move (*it);
        else
        {
            r.id = id;
            r.pan = std::make_unique<Knob> (-1.0, 1.0, 0.0, "pan");
            r.vol = std::make_unique<Knob> (0.0, 1.0, 0.8, "volume");
            for (auto* k : { r.pan.get(), r.vol.get() })
            {
                addAndMakeVisible (k);
                const bool isPan = k == r.pan.get();
                k->onValueChange = [this, id, isPan, k]
                {
                    // a knob drag is one undo step (B.c1 ... B.endGesture, ended by the main view)
                    state.beginGesture();
                    js::set (model::chan (state.project(), id), isPan ? "pan" : "vol", k->getValue());
                    state.changed();
                };
            }
        }
        const auto name = js::get (c, "name").toString();
        r.pan->setTooltip (name + " pan");
        r.vol->setTooltip (name + " volume");
        r.pan->setValue (js::toNumber (c, "pan"), juce::dontSendNotification);
        r.vol->setValue (js::toNumber (c, "vol"), juce::dontSendNotification);
        next.push_back (std::move (r));
    }
    for (auto& old : rows) // removed channels' knobs go
        if (old.pan != nullptr)
        {
            removeChildComponent (old.pan.get());
            removeChildComponent (old.vol.get());
        }
    rows = std::move (next);
}

juce::Rectangle<int> ChannelRack::rowBounds (int i) const { return { 0, barHeight + 6 + i * rowHeight - scrollY, getWidth(), rowHeight }; }
juce::Rectangle<int> ChannelRack::ledBounds (int i) const { return rowBounds (i).withX (padX).withWidth (ledW).withSizeKeepingCentre (ledW, ledW); }
juce::Rectangle<int> ChannelRack::nameBounds (int i) const
{
    return rowBounds (i).withX (padX + ledW + gap + knobW + gap + knobW + gap + insW + gap).withWidth (nameW).withSizeKeepingCentre (nameW, 30);
}
juce::Rectangle<int> ChannelRack::stepBounds (int r, int s) const { return rowBounds (r).withX (stepX (s)).withWidth (24).withSizeKeepingCentre (24, 30); }

void ChannelRack::resized()
{
    auto bar = getLocalBounds().removeFromTop (barHeight).reduced (10, 7);
    prevPat.setBounds (bar.removeFromLeft (30));
    bar.removeFromLeft (4);
    patName.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (4);
    nextPat.setBounds (bar.removeFromLeft (30));
    bar.removeFromLeft (8);
    newPat.setBounds (bar.removeFromLeft (56));
    addChannel.setBounds (bar.removeFromRight (130));
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto r = rowBounds (static_cast<int> (i));
        rows[i].pan->setBounds (r.withX (padX + ledW + gap).withWidth (knobW).withSizeKeepingCentre (knobW, knobW));
        rows[i].vol->setBounds (r.withX (padX + ledW + gap + knobW + gap).withWidth (knobW).withSizeKeepingCentre (knobW, knobW));
        const bool visible = r.getY() >= barHeight - 4 && r.getBottom() <= getHeight() + rowHeight;
        rows[i].pan->setVisible (visible);
        rows[i].vol->setVisible (visible);
    }
}

void ChannelRack::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (colours::line);
    g.drawHorizontalLine (barHeight, 0, static_cast<float> (getWidth()));
    const auto* channels = js::get (state.project(), "channels").getArray();
    if (channels == nullptr)
        return;
    const auto p = pattern();
    const int len = static_cast<int> (js::toNumber (p, "len"));
    bool solo = false;
    for (auto& c : *channels)
        solo = solo || js::truthy (js::get (c, "solo"));
    const auto accent = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel()) != nullptr ? dynamic_cast<BeatbenchLookAndFeel&> (getLookAndFeel()).accent()
                                                                                         : juce::Colour (0xff5fd6bd);
    g.saveState();
    g.reduceClipRegion (getLocalBounds().withTrimmedTop (barHeight + 1));
    for (int i = 0; i < channels->size(); ++i)
    {
        const auto& c = channels->getReference (i);
        const auto id = js::get (c, "id").toString();
        const auto colour = hex (js::get (c, "color").toString());
        const bool muted = js::truthy (js::get (c, "mute")), off = muted || (solo && ! js::truthy (js::get (c, "solo")));
        const bool selected = js::looseEquals (js::get (state.project(), "sel"), js::get (c, "id"));

        // .led
        const auto led = ledBounds (i).toFloat();
        g.setColour (muted ? juce::Colour (0xff2a2f38) : accent);
        g.fillEllipse (led);
        // .ins
        const auto ins = rowBounds (i).withX (padX + ledW + gap + 2 * (knobW + gap)).withWidth (insW).withSizeKeepingCentre (insW, 24).toFloat();
        g.setColour (juce::Colour (0xff1a1e25));
        g.fillRoundedRectangle (ins, 4);
        g.setColour (juce::Colour (0xff30363f));
        g.drawRoundedRectangle (ins, 4, 1);
        g.setColour (colours::dim);
        g.setFont (font (Face::groteskBold, 13));
        g.drawText (juce::String (i + 1), ins, juce::Justification::centred, false);
        // .cn: the name button with the channel's colour on its left
        const auto name = nameBounds (i).toFloat();
        const float alpha = off ? .45f : 1.0f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3b4250).withMultipliedAlpha (alpha), 0, name.getY(), juce::Colour (0xff333a46).withMultipliedAlpha (alpha), 0,
                                                 name.getBottom(), false));
        g.fillRoundedRectangle (name, 6);
        g.setColour (selected ? colour : juce::Colour (0xff454d5c));
        g.drawRoundedRectangle (name, 6, 1);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (name.withWidth (4), 2);
        g.setColour (colours::ink.withMultipliedAlpha (alpha));
        g.setFont (font (Face::interMedium, 14));
        g.drawText (js::get (c, "name").toString(), name.toNearestInt().withTrimmedLeft (12).withTrimmedRight (6), juce::Justification::centredLeft, true);

        // the step cells (.st i): darker every other group of four, lit in the channel colour
        const auto data = js::get (js::get (p, "data"), id);
        const auto* steps = js::get (data, "steps").getArray();
        const auto* notes = js::get (data, "notes").getArray();
        if (notes != nullptr && notes->size() > 0)
        {
            const auto box = rowBounds (i).withX (stepX (0)).withRight (stepX (len - 1) + 24).withSizeKeepingCentre (stepX (len - 1) + 24 - stepX (0), 30);
            g.setColour (juce::Colour (0xff1a1e25));
            g.fillRoundedRectangle (box.toFloat(), 5);
            g.setColour (colour.withMultipliedAlpha (alpha));
            for (auto& note : *notes)
            {
                const double s = js::toNumber (note, "s"), l = js::toNumber (note, "l"), pitch = js::toNumber (note, "p");
                const float x = static_cast<float> (box.getX() + s / len * box.getWidth());
                const float w = std::max (2.0f, static_cast<float> (l / len * box.getWidth()));
                const float y = static_cast<float> (box.getBottom() - 4 - std::fmod (pitch - 36, 48) / 48 * (box.getHeight() - 8));
                g.fillRect (x, y - 1.5f, w, 3.0f);
            }
            continue;
        }
        for (int s = 0; s < len; ++s)
        {
            const auto cell = stepBounds (i, s).toFloat();
            const double v = steps != nullptr && s < steps->size() ? js::toNumber (steps->getReference (s)) : 0;
            if (v > 0)
            {
                const float o = static_cast<float> (v < .99 ? .3 + .7 * v : 1.0) * alpha;
                g.setGradientFill (juce::ColourGradient (mix (colour, 85, juce::Colours::white).withMultipliedAlpha (o), 0, cell.getY(), colour.withMultipliedAlpha (o), 0,
                                                         cell.getBottom(), false));
            }
            else
            {
                const bool group = (s >> 2) % 2 != 0;
                const auto top = group ? juce::Colour (0xff464e5d) : juce::Colour (0xff3b424f), bottom = group ? juce::Colour (0xff3e4553) : juce::Colour (0xff343a46);
                g.setGradientFill (juce::ColourGradient (top.withMultipliedAlpha (alpha), 0, cell.getY(), bottom.withMultipliedAlpha (alpha), 0, cell.getBottom(), false));
            }
            g.fillRoundedRectangle (cell, 5);
        }
        if (selected) // .sdot
        {
            g.setColour (colour);
            g.fillEllipse (static_cast<float> (stepX (len - 1) + 24 + 8), static_cast<float> (rowBounds (i).getCentreY() - 3), 6, 6);
        }
    }
    g.restoreState();
}

int ChannelRack::hitRow (juce::Point<int> p) const
{
    for (int i = 0; i < static_cast<int> (rows.size()); ++i)
        if (rowBounds (i).contains (p) && p.y > barHeight)
            return i;
    return -1;
}

std::pair<int, int> ChannelRack::hitStep (juce::Point<int> p) const
{
    const int r = hitRow (p);
    if (r < 0)
        return { -1, -1 };
    const int len = static_cast<int> (js::toNumber (pattern(), "len"));
    for (int s = 0; s < len; ++s)
        if (stepBounds (r, s).expanded (1, 0).contains (p))
            return { r, s };
    return { r, -1 };
}

void ChannelRack::setStep (int r, int s, double value)
{
    auto cellVar = model::cell (pattern(), rows[static_cast<size_t> (r)].id);
    auto* steps = js::get (cellVar, "steps").getArray();
    if (steps == nullptr || s >= steps->size())
        return;
    if ((js::toNumber (steps->getReference (s)) != 0) == (value != 0) && value != .5)
        return; // setStep: nothing to change
    steps->set (s, value);
    state.changed();
    repaint (rowBounds (r));
    if (value > 0 && onAudition)
        onAudition (model::chan (state.project(), rows[static_cast<size_t> (r)].id));
}

void ChannelRack::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    const auto [r, s] = hitStep (p);
    if (r < 0)
        return;
    const auto id = rows[static_cast<size_t> (r)].id;
    auto ch = model::chan (state.project(), id);
    if (s >= 0)
    {
        const auto* steps = js::get (model::cell (pattern(), id), "steps").getArray();
        const double v0 = steps != nullptr && s < steps->size() ? js::toNumber (steps->getReference (s)) : 0;
        state.commit();
        if (e.mods.isShiftDown() && e.mods.isLeftButtonDown())
        {
            setStep (r, s, v0 > 0 && v0 <= .6 ? 1.0 : .5); // a soft hit, or back to full
            if (onHint)
                onHint ("Step velocity " + juce::String (juce::roundToInt ((v0 > 0 && v0 <= .6 ? 1.0 : .5) * 100)) + "%");
            return;
        }
        paintRow = r;
        paintValue = e.mods.isPopupMenu() ? 0 : (v0 != 0 ? 0 : 1);
        setStep (r, s, paintValue);
        return;
    }
    if (ledBounds (r).expanded (4).contains (p))
    {
        state.commit();
        if (e.mods.isPopupMenu()) // right-click solos
        {
            const bool solo = ! js::truthy (js::get (ch, "solo"));
            for (auto& c : *js::get (state.project(), "channels").getArray())
                js::set (c, "solo", false);
            js::set (ch, "solo", solo);
        }
        else
            js::set (ch, "mute", ! js::truthy (js::get (ch, "mute")));
        state.changed();
        repaint();
        return;
    }
    if (nameBounds (r).contains (p))
    {
        js::set (state.project(), "sel", id); // selecting is not an undo step
        state.changed();
        repaint();
        if (onAudition)
            onAudition (ch);
    }
}

void ChannelRack::mouseDrag (const juce::MouseEvent& e)
{
    if (paintRow < 0)
        return;
    // drag to paint across steps (in the row the stroke started in, as rack.js)
    const auto [r, s] = hitStep ({ e.getPosition().x, rowBounds (paintRow).getCentreY() });
    if (r == paintRow && s >= 0)
        setStep (r, s, paintValue);
}

void ChannelRack::mouseUp (const juce::MouseEvent&) { paintRow = -1; }

void ChannelRack::mouseMove (const juce::MouseEvent& e)
{
    if (! onHint)
        return;
    const auto [r, s] = hitStep (e.getPosition());
    if (s >= 0)
        onHint ("Click to add or remove steps, drag to paint, right-click to erase. Scroll over a lit step to change its velocity; Shift-click for a soft hit.");
    else if (r >= 0 && ledBounds (r).expanded (4).contains (e.getPosition()))
        onHint ("Channel on or off. Right-click to solo it.");
    else if (r >= 0 && nameBounds (r).contains (e.getPosition()))
        onHint ("Click to select and hear it.");
}

void ChannelRack::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto [r, s] = hitStep (e.getPosition());
    if (s >= 0)
    {
        auto* steps = js::get (model::cell (pattern(), rows[static_cast<size_t> (r)].id), "steps").getArray();
        const double v0 = js::toNumber (steps->getReference (s));
        if (v0 > 0)
        {
            // scroll over a lit step: velocity in tenths, 10..100%, one undo step per scroll
            state.beginGesture();
            const double v = juce::jlimit (.1, 1.0, std::round ((v0 + (w.deltaY > 0 ? .1 : -.1)) * 10) / 10);
            steps->set (s, v);
            state.changed();
            repaint (rowBounds (r));
            if (onHint)
                onHint ("Step velocity " + juce::String (juce::roundToInt (v * 100)) + "%");
            return;
        }
    }
    // otherwise scroll the rows
    const int content = static_cast<int> (rows.size()) * rowHeight + barHeight + 12;
    scrollY = juce::jlimit (0, std::max (0, content - getHeight()), scrollY - juce::roundToInt (w.deltaY * 120));
    resized();
    repaint();
}

void ChannelRack::changePattern (int delta)
{
    auto* pats = js::get (state.project(), "patterns").getArray();
    if (pats == nullptr || pats->isEmpty())
        return;
    int i = 0;
    for (int k = 0; k < pats->size(); ++k)
        if (js::looseEquals (js::get (pats->getReference (k), "id"), js::get (state.project(), "cur")))
            i = k;
    i = (i + delta + pats->size()) % pats->size();
    js::set (state.project(), "cur", js::get (pats->getReference (i), "id"));
    state.changed();
}

void ChannelRack::newPattern()
{
    state.commit();
    auto* pats = js::get (state.project(), "patterns").getArray();
    const int len = 16;
    auto p = model::mkPat ("Pattern " + juce::String (pats->size() + 1), len);
    pats->add (p);
    js::set (state.project(), "cur", js::get (p, "id"));
    state.changed();
}

void ChannelRack::addChannelMenu()
{
    // a menu of the categories, each with its sounds (the sound picker comes later)
    juce::PopupMenu menu;
    const auto& cat = model::SoundCatalog::builtIn();
    for (auto& c : cat.categories())
    {
        juce::PopupMenu sub;
        for (auto* s : cat.inCategory (c.name))
            sub.addItem (s->name, [this, id = s->id]
            {
                state.commit();
                auto ch = model::mkCh (id);
                js::get (state.project(), "channels").getArray()->add (ch);
                js::set (state.project(), "sel", js::get (ch, "id"));
                state.changed();
                if (onAudition)
                    onAudition (ch);
            });
        menu.addSubMenu (c.name, sub);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addChannel));
}
} // namespace bb::ui
