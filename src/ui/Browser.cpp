#include "ui/Browser.h"

#include "model/JsValue.h"

namespace bb::ui
{
namespace
{
const juce::Colour pcol[] = { juce::Colour (0xfff0717d), juce::Colour (0xff5fd6bd), juce::Colour (0xff8193f5), juce::Colour (0xfff3a65f),
                              juce::Colour (0xffcf86ec), juce::Colour (0xffe9cf6a), juce::Colour (0xff6fd3e2), juce::Colour (0xfff08fb5) }; // B.PCOL
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
} // namespace

Browser::Browser()
{
    search.setTextToShowWhenEmpty ("Search", colours::dim);
    search.setFont (font (Face::interRegular, 14));
    search.setIndents (10, 7);
    search.setTitle ("Search the browser");
    search.onTextChange = [this] { scroll.setCurrentRangeStart (0); rebuild(); };
    search.onEscapeKey = [this] { search.clear(); rebuild(); };
    addAndMakeVisible (search);
    scroll.addListener (this);
    scroll.setAutoHide (true);
    addAndMakeVisible (scroll);
    rebuild();
}

void Browser::setProject (const juce::var& p)
{
    project = p;
    rebuild();
}

juce::StringArray Browser::openCategories() const
{
    juce::StringArray a;
    for (auto& c : open)
        a.add (c);
    return a;
}

void Browser::setOpenCategories (const juce::StringArray& names)
{
    open.clear();
    for (auto& n : names)
        open.insert (n);
    rebuild();
}

void Browser::rebuild()
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto q = search.getText().trim();
    const auto matches = [&q] (const juce::String& s) { return q.isEmpty() || s.containsIgnoreCase (q); };
    rows.clear();

    rows.push_back ({ Kind::header, {}, "Sounds", {}, {} });
    if (q.isNotEmpty())
    {
        const auto hits = cat.search (q, 500);
        for (size_t i = 0; i < std::min<size_t> (hits.size(), 60); ++i)
            rows.push_back ({ Kind::sound, hits[i]->id, hits[i]->name, hits[i]->cat, hex (hits[i]->color) });
        if (hits.empty())
            rows.push_back ({ Kind::note, {}, "No matching sounds", {}, {} });
        else if (hits.size() > 60)
            rows.push_back ({ Kind::note, {}, juce::String (hits.size()) + " matches: refine the search", {}, {} });
    }
    else
    {
        for (auto& c : cat.categories())
        {
            const auto ids = cat.inCategory (c.name);
            const bool on = open.count (c.name) != 0;
            rows.push_back ({ Kind::category, c.name, c.name, juce::String (ids.size()), hex (c.color), on });
            if (on)
                for (auto* s : ids)
                    rows.push_back ({ Kind::sound, s->id, s->name, {}, hex (s->color) });
        }
    }

    rows.push_back ({ Kind::header, {}, "Patterns", {}, {} });
    int shownPatterns = 0;
    if (auto* pats = js::get (project, "patterns").getArray())
        for (int i = 0; i < pats->size(); ++i)
        {
            const auto& p = pats->getReference (i);
            const auto name = js::get (p, "name").toString();
            if (! matches (name))
                continue;
            const double bars = js::toNumber (p, "len") / 16;
            const auto colour = js::get (p, "color").isString() ? hex (js::get (p, "color").toString()) : pcol[i % 8];
            rows.push_back ({ Kind::pattern, js::get (p, "id").toString(), name, juce::String (bars) + (bars > 1 ? " bars" : " bar"), colour,
                              js::looseEquals (js::get (p, "id"), js::get (project, "cur")) });
            ++shownPatterns;
        }
    if (shownPatterns == 0)
        rows.push_back ({ Kind::note, {}, "No matching patterns", {}, {} });

    rows.push_back ({ Kind::header, {}, "Grooves", {}, {} });
    const auto& grooves = model::SoundCatalog::builtInGrooves();
    int shownGrooves = 0;
    for (size_t i = 0; i < grooves.size(); ++i)
        if (matches (grooves[i].name + grooves[i].tag))
        {
            rows.push_back ({ Kind::groove, juce::String (static_cast<int> (i)), grooves[i].name,
                              grooves[i].tag + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (grooves[i].bpm, 0) + " BPM", pcol[i % 8] });
            ++shownGrooves;
        }
    if (shownGrooves == 0)
        rows.push_back ({ Kind::note, {}, "No matching grooves", {}, {} });

    hover = -1;
    resized();
    repaint();
}

int Browser::rowHeight (const Row& r) const
{
    switch (r.kind)
    {
        case Kind::header: return 34;  // .bsec h4: 13px, margins 12/4
        case Kind::pattern:
        case Kind::groove: return 42;  // two lines
        case Kind::sound: return r.small.isNotEmpty() ? 42 : 28;
        case Kind::category:
        case Kind::note: return 28;
    }
    return 28;
}

int Browser::rowAt (int y) const
{
    if (! listArea.contains (listArea.getX(), y))
        return -1;
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const int h = rowHeight (rows[i]);
        if (y >= top && y < top + h)
            return static_cast<int> (i);
        top += h;
    }
    return -1;
}

void Browser::resized()
{
    auto area = getLocalBounds();
    search.setBounds (area.removeFromTop (52).reduced (10)); // .bh: padding 10, input 32
    scroll.setBounds (area.removeFromRight (8));
    listArea = area.withTrimmedLeft (8);
    int total = 0;
    for (auto& r : rows)
        total += rowHeight (r);
    scroll.setRangeLimits (0, total + 14);
    scroll.setCurrentRange (scroll.getCurrentRangeStart(), listArea.getHeight());
}

void Browser::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (juce::Colour (0xff111418));
    g.drawVerticalLine (getWidth() - 1, 0, static_cast<float> (getHeight()));

    g.saveState();
    g.reduceClipRegion (listArea);
    int top = listArea.getY() - static_cast<int> (scroll.getCurrentRangeStart());
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto& r = rows[i];
        const int h = rowHeight (r);
        const auto box = juce::Rectangle<int> (listArea.getX(), top, listArea.getWidth(), h);
        top += h;
        if (box.getBottom() < listArea.getY() || box.getY() > listArea.getBottom())
            continue;
        auto inner = box.reduced (0, 1).toFloat();
        if (r.kind == Kind::header)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (r.text, box.withTrimmedTop (12).withTrimmedLeft (6), juce::Justification::topLeft, false);
            continue;
        }
        if (r.kind == Kind::note)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawText (r.text, box.withTrimmedLeft (8), juce::Justification::centredLeft, true);
            continue;
        }
        const bool selected = (r.kind == Kind::sound && static_cast<int> (i) == selectedSound) || (r.kind == Kind::pattern && r.open);
        if (selected || static_cast<int> (i) == hover)
        {
            g.setColour (selected ? mix (r.colour, 18, juce::Colour (0xff20242c)) : juce::Colour (0xff292e38));
            g.fillRoundedRectangle (inner, 7);
        }
        auto content = box.withTrimmedLeft (r.kind == Kind::sound && search.getText().trim().isEmpty() ? 30 : 8).withTrimmedRight (8);
        if (r.kind == Kind::category)
        {
            // chevron, rotated when open
            juce::Path chev;
            chev.startNewSubPath (-2, -4);
            chev.lineTo (2, 0);
            chev.lineTo (-2, 4);
            const auto c = content.removeFromLeft (12).getCentre().toFloat();
            chev.applyTransform (juce::AffineTransform::rotation (r.open ? juce::MathConstants<float>::halfPi : 0).translated (c));
            g.setColour (colours::dim);
            g.strokePath (chev, juce::PathStrokeType (2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            content.removeFromLeft (8);
        }
        // the coloured dot
        const auto dot = content.removeFromLeft (9).withSizeKeepingCentre (9, 9).toFloat();
        g.setColour (r.colour);
        g.fillEllipse (dot);
        content.removeFromLeft (9);
        if (r.kind == Kind::category)
        {
            g.setColour (juce::Colour (0xff6f788a));
            g.setFont (font (Face::interRegular, 12));
            g.drawText (r.small, content.removeFromRight (30), juce::Justification::centredRight, false);
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content, juce::Justification::centredLeft, true);
        }
        else if (r.small.isNotEmpty())
        {
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content.withTrimmedTop (4).withHeight (18), juce::Justification::centredLeft, true);
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawText (r.small, content.withTrimmedTop (21).withHeight (17), juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (colours::ink);
            g.setFont (font (Face::interRegular, 14));
            g.drawText (r.text, content, juce::Justification::centredLeft, true);
        }
    }
    g.restoreState();
}

juce::String Browser::hintFor (const Row& r) const
{
    switch (r.kind)
    {
        case Kind::category: return (r.open ? "Close " : "Open ") + r.text + ": " + r.small + " sounds";
        case Kind::sound: return r.text + ": click to hear it";
        case Kind::pattern: return "Click to edit this pattern, double-click to rename it, right-click for more. Drag it onto the playlist to place it.";
        case Kind::groove: return "Adds this drum groove as a new pattern and sets the tempo";
        case Kind::header:
        case Kind::note: break;
    }
    return {};
}

void Browser::mouseMove (const juce::MouseEvent& e)
{
    const int i = rowAt (e.y);
    if (i != hover)
    {
        hover = i;
        repaint();
        if (i >= 0 && onHint)
            if (const auto h = hintFor (rows[static_cast<size_t> (i)]); h.isNotEmpty())
                onHint (h);
    }
}

void Browser::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void Browser::mouseDown (const juce::MouseEvent& e)
{
    const int i = rowAt (e.y);
    if (i < 0)
        return;
    const auto r = rows[static_cast<size_t> (i)];
    if (r.kind == Kind::category)
    {
        if (open.count (r.id) != 0)
            open.erase (r.id);
        else
            open.insert (r.id);
        rebuild();
        if (onOpenCategoriesChanged)
            onOpenCategoriesChanged();
    }
    else if (r.kind == Kind::sound)
    {
        selectedSound = i;
        repaint();
        if (onPreview)
            onPreview (r.id);
    }
    else if (r.kind == Kind::pattern || r.kind == Kind::groove)
    {
        if (onHint)
            onHint (r.kind == Kind::pattern ? "Editing patterns comes in Phase 4" : "Adding grooves comes in Phase 4");
    }
}

void Browser::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    scroll.setCurrentRangeStart (scroll.getCurrentRangeStart() - w.deltaY * 120);
    repaint();
}
} // namespace bb::ui
