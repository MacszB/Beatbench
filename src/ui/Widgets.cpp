#include "ui/Widgets.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace bb::ui
{
namespace
{
juce::Colour accentOf (const juce::Component& c)
{
    if (auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel()))
        return lf->accent();
    return juce::Colour (0xff5fd6bd);
}
} // namespace

// ---------------------------------------------------------------------------
void Lcd::setText (const juce::String& main, const juce::String& unit)
{
    if (main == text && unit == small)
        return;
    text = main;
    small = unit;
    repaint();
}

void Lcd::paint (juce::Graphics& g)
{
    // .lcd: gradient #0e1115 -> #14181d, border #0b0d10, radius 6, inset shadow
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setGradientFill (juce::ColourGradient (colours::lcdTop, 0, r.getY(), colours::lcdBottom, 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawHorizontalLine (1, r.getX() + 4, r.getRight() - 4);
    g.setColour (juce::Colour (0xff0b0d10));
    g.drawRoundedRectangle (r, 6, 1);

    const auto accent = accentOf (*this);
    auto area = getLocalBounds().reduced (10, 0);
    g.setColour (accent);
    g.setFont (font (Face::groteskBold, fontHeight)); // 600: Bold stands in (no static SemiBold)
    if (small.isEmpty())
    {
        g.drawFittedText (text, area, justification, 1, 1.0f);
        return;
    }
    const auto mainFont = font (Face::groteskBold, fontHeight);
    const int w = juce::GlyphArrangement::getStringWidthInt (mainFont, text);
    g.drawText (text, area.removeFromLeft (w + 2), juce::Justification::centredLeft, false);
    area.removeFromLeft (6);
    g.setColour (mix (accent, 62, juce::Colour (0xff20242c))); // .lcd small
    g.setFont (font (Face::interSemiBold, 13));
    g.drawText (small, area, juce::Justification::centredLeft, false);
}

// ---------------------------------------------------------------------------
void TempoLcd::setBpm (double bpm)
{
    value = bpm;
    setText (juce::String (bpm, 1), "BPM");
}

void TempoLcd::change (double v)
{
    v = juce::jlimit (40.0, 240.0, std::round (v * 10) / 10);
    if (v == value)
        return;
    setBpm (v);
    if (onChange)
        onChange (v);
}

namespace
{
// While a value is dragged the pointer is hidden and the drag has no end (it doesn't stop at the edge of
// the screen); let go, and the pointer is where it was picked up, as in FL Studio.
void hideWhileDragging (const juce::MouseEvent& e)
{
    auto source = e.source;
    if (source.isMouse() && ! source.isUnboundedMouseMovementEnabled() && e.mouseWasDraggedSinceMouseDown())
        source.enableUnboundedMouseMovement (true, false);
}
bool isHidden (const juce::MouseEvent& e) { return e.source.isUnboundedMouseMovementEnabled(); }
void showAgain (const juce::MouseEvent& e)
{
    auto source = e.source;
    source.enableUnboundedMouseMovement (false);
    source.setScreenPosition (source.getLastMouseDownPosition());
}
} // namespace

void TempoLcd::mouseDown (const juce::MouseEvent&) { dragStart = value; }

void TempoLcd::mouseUp (const juce::MouseEvent& e)
{
    if (isHidden (e))
        showAgain (e);
}

void TempoLcd::mouseDrag (const juce::MouseEvent& e)
{
    hideWhileDragging (e);
    const double perPixel = e.mods.isShiftDown() ? 0.05 : 0.5; // Shift for fine
    change (dragStart - e.getDistanceFromDragStartY() * perPixel);
}

void TempoLcd::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    change (value + (w.deltaY > 0 ? 1 : -1) * (e.mods.isShiftDown() ? 0.1 : 1));
}

void TempoLcd::mouseDoubleClick (const juce::MouseEvent&)
{
    auto* editor = new juce::TextEditor();
    editor->setText (juce::String (value, 1));
    editor->setJustification (juce::Justification::centred);
    editor->setSize (90, 28);
    editor->selectAll();
    juce::Component::SafePointer<TempoLcd> self (this);
    editor->onReturnKey = [self, editor]
    {
        if (self != nullptr)
            self->change (editor->getText().getDoubleValue());
        if (auto* box = editor->findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    };
    juce::CallOutBox::launchAsynchronously (std::unique_ptr<juce::Component> (editor), getScreenBounds(), nullptr);
}

// ---------------------------------------------------------------------------
Knob::Knob (double min, double max, double def, const juce::String& label)
    : juce::Slider (juce::Slider::RotaryVerticalDrag, juce::Slider::NoTextBox)
{
    setVelocityModeParameters (1.0, 1, 0.0, false); // (Ctrl doesn't switch to another way of dragging halfway)
    setRange (min, max);
    setValue (def, juce::dontSendNotification);
    setDoubleClickReturnValue (true, def);
    setMouseDragSensitivity (200);
    setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    setTitle (label);
    setTooltip (label);
    setPopupDisplayEnabled (true, true, nullptr);
    textFromValueFunction = [this] (double v) { return format (key, v); }; // (the pop-up while dragging reads the same)
}

juce::String Knob::format (const juce::String& k, double v)
{
    const auto r = [] (double x) { return juce::String (juce::roundToInt (x)); };
    if (k == "pan")
        return std::abs (v) < .01 ? juce::String ("centered") : r (std::abs (v) * 100) + "% " + (v < 0 ? "left" : "right");
    if (k.startsWith ("eq"))
        return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB";
    if (k == "swing")
        return r (v / .6 * 100) + "%";
    if (k == "tune")
        return (v > 0 ? "+" : "") + (std::abs (std::fmod (v, 1.0)) > .01 ? juce::String (v, 2) : r (v)) + " semitones";
    if (k == "att")
        return r (v * v * 800) + " ms extra attack";
    if (k == "glide")
        return v <= 0 ? juce::String ("off") : r (v * v * 1000) + " ms from note to note";
    if (k == "rel")
        return r ((.5 + 1.5 * v) * 100) + "% length";
    if (k == "drel")
        return r (v * 1000) + " ms release";
    if (k == "mwid")
        return r (v * 100) + "% width";
    if (k == "ascoff")
        return std::abs (v) < .0005 ? juce::String ("on the hit")
                                   : (v > 0 ? "+" : juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92"))) + r (std::abs (v) * 1000) + " ms " + (v > 0 ? "late" : "early");
    return r (v * 100) + "%";
}

juce::String Knob::getTooltip()
{
    const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
    // its own tooltip leads when it has one ("Kick tone"), else its name; then the value
    const auto own = juce::Slider::getTooltip(), head = own.isNotEmpty() ? own : getTitle();
    const auto value = getTextFromValue (getValue()).trim();
    return (head.isEmpty() ? value : head + (head.containsChar (':') ? dot : juce::String (": ")) + value) + dot + "drag, scroll or double-click to reset";
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    const bool hidden = isHidden (e);
    juce::Slider::mouseUp (e);
    if (hidden)
        showAgain (e);
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    hideWhileDragging (e);
    juce::Slider::setMouseDragSensitivity (e.mods.isShiftDown() ? normalSensitivity * 6 : normalSensitivity); // Shift for fine
    juce::Slider::mouseDrag (e);
}

// ---------------------------------------------------------------------------
void StereoMeter::setLevels (float left, float right)
{
    if (std::abs (left - l) < 1e-4f && std::abs (right - r) < 1e-4f)
        return;
    l = left;
    r = right;
    repaint();
}

void StereoMeter::paint (juce::Graphics& g)
{
    // .mm b: 5px bars, gradient #4fcfb4 -> #8fe0a0 65% -> sun 82% -> coral; dark where unlit
    const auto area = getLocalBounds().toFloat();
    const float barH = 5, gap = 3, top = area.getCentreY() - barH - gap / 2;
    juce::ColourGradient grad (juce::Colour (0xff4fcfb4), area.getX(), 0, colours::coral, area.getRight(), 0, false);
    grad.addColour (0.65, juce::Colour (0xff8fe0a0));
    grad.addColour (0.82, colours::sun);
    const auto toFill = [] (float peak) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak, -60.0f) + 60.0f) / 60.0f); };
    for (int i = 0; i < 2; ++i)
    {
        const auto bar = juce::Rectangle<float> (area.getX(), top + i * (barH + gap), area.getWidth(), barH);
        g.setColour (colours::bg0);
        g.fillRoundedRectangle (bar, 3);
        g.saveState();
        g.reduceClipRegion (bar.withWidth (bar.getWidth() * toFill (i == 0 ? l : r)).toNearestInt());
        g.setGradientFill (grad);
        g.fillRoundedRectangle (bar, 3);
        g.restoreState();
    }
}

// ---------------------------------------------------------------------------
IconButton::IconButton (const juce::String& name, const juce::String& svgMarkup) : juce::Button (name)
{
    if (svgMarkup.isNotEmpty())
        if (auto xml = juce::XmlDocument::parse (svgMarkup.replace ("currentColor", "#dfe3ea")))
        {
            // icons fill with the text colour unless they say otherwise
            if (! xml->hasAttribute ("fill"))
                xml->setAttribute ("fill", "#dfe3ea");
            icon = juce::Drawable::createFromSVG (*xml);
        }
    setTitle (name);
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = getLookAndFeel();
    if (accentFill)
    {
        // #play.on: gradient #ff8f98 -> #f0707c, border #ff9da5
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffff8f98), 0, r.getY(), juce::Colour (0xfff0707c), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 6);
        g.setColour (juce::Colour (0xffff9da5));
        g.drawRoundedRectangle (r, 6, 1);
    }
    else
    {
        lf.drawButtonBackground (g, *this, {}, highlighted, down);
    }
    if (icon != nullptr)
    {
        auto d = icon->createCopy();
        if (accentFill)
            d->replaceColour (colours::ink, juce::Colour (0xff2a0f12));
        d->drawWithin (g, getLocalBounds().toFloat().withSizeKeepingCentre (16, 16), juce::RectanglePlacement::centred, 1.0f);
    }
    else
    {
        g.setColour (colours::ink);
        g.setFont (font (Face::interMedium, 13.5f));
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
    if (pinned)
    {
        g.setColour (accentOf (*this));
        g.fillEllipse (static_cast<float> (getWidth()) - 8, 3, 5, 5);
    }
}

// ---------------------------------------------------------------------------
void ModeSwitch::setSong (bool song)
{
    songMode = song;
    repaint();
}

void ModeSwitch::paint (juce::Graphics& g)
{
    // .psw: #111418 well, border #0b0d10, radius 7; the chosen side lit
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff111418));
    g.fillRoundedRectangle (r, 7);
    g.setColour (juce::Colour (0xff0b0d10));
    g.drawRoundedRectangle (r, 7, 1);
    const auto inner = r.reduced (2);
    const auto half = inner.getWidth() / 2;
    const auto accent = accentOf (*this);
    for (int i = 0; i < 2; ++i)
    {
        const auto cell = inner.withX (inner.getX() + i * half).withWidth (half);
        const bool on = (i == 1) == songMode;
        if (on)
        {
            g.setColour (mix (accent, 22, colours::bg2));
            g.fillRoundedRectangle (cell, 5);
        }
        g.setColour (on ? accent : colours::dim);
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (i == 0 ? "Pat" : "Song", cell, juce::Justification::centred, false);
    }
}

void ModeSwitch::mouseDown (const juce::MouseEvent& e)
{
    setSong (e.x > getWidth() / 2);
    if (onChange)
        onChange (songMode);
}

// ---------------------------------------------------------------------------
ChoiceSwitch::ChoiceSwitch (juce::StringArray choices) : names (std::move (choices)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

juce::Rectangle<float> ChoiceSwitch::cell (int i) const
{
    // as wide as its words, the space left shared out evenly
    auto r = getLocalBounds().toFloat().reduced (2);
    const auto f = font (Face::interMedium, 12.5f);
    float sum = 0, x = 0, w = 0;
    for (int k = 0; k < names.size(); ++k)
    {
        const float t = juce::GlyphArrangement::getStringWidth (f, names[k]);
        x += k < i ? t : 0;
        w = k == i ? t : w;
        sum += t;
    }
    const float extra = (r.getWidth() - sum) / static_cast<float> (names.size());
    return { r.getX() + x + extra * static_cast<float> (i), r.getY(), w + extra, r.getHeight() };
}

int ChoiceSwitch::at (juce::Point<int> p) const
{
    for (int i = 0; i < names.size(); ++i)
        if (cell (i).contains (p.toFloat()))
            return i;
    return -1;
}

void ChoiceSwitch::paint (juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat();
    g.setColour (colours::bg0.withAlpha (.8f));
    g.fillRoundedRectangle (box, 8);
    g.setColour (colours::line);
    g.drawRoundedRectangle (box.reduced (.5f), 8, 1);
    const auto acc = accentOf (*this);
    g.setFont (font (Face::interMedium, 12.5f));
    for (int i = 0; i < names.size(); ++i)
    {
        const auto r = cell (i);
        if (i == chosen)
        {
            g.setColour (acc.withAlpha (.22f));
            g.fillRoundedRectangle (r, 6);
            g.setColour (acc.withAlpha (.6f));
            g.drawRoundedRectangle (r.reduced (.5f), 6, 1);
        }
        else if (i == hover)
        {
            g.setColour (juce::Colours::white.withAlpha (.06f));
            g.fillRoundedRectangle (r, 6);
        }
        g.setColour (i == chosen ? colours::ink : colours::ink.withAlpha (.72f));
        g.drawText (names[i], r, juce::Justification::centred, false);
        if (static_cast<size_t> (i) < dots.size() && dots[static_cast<size_t> (i)])
        {
            const float t = juce::GlyphArrangement::getStringWidth (font (Face::interMedium, 12.5f), names[i]);
            g.setColour (acc);
            g.fillEllipse (juce::Rectangle<float> (5, 5).withCentre ({ std::min (r.getRight() - 5, r.getCentreX() + t / 2 + 6), r.getCentreY() - 4 }));
        }
    }
}

void ChoiceSwitch::mouseMove (const juce::MouseEvent& e)
{
    if (const int h = at (e.getPosition()); h != hover)
    {
        hover = h;
        repaint();
    }
}

void ChoiceSwitch::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void ChoiceSwitch::mouseDown (const juce::MouseEvent& e)
{
    const int i = at (e.getPosition());
    if (i < 0 || i == chosen)
        return;
    setChosen (i);
    if (onChange)
        onChange (i);
}

// ---------------------------------------------------------------------------
void Logo::paint (juce::Graphics& g)
{
    // .logo i: 12px coral square, radius 3, mint shadow 5px 5px; gap 9; Space Grotesk 700 18px
    const float y = getHeight() / 2.0f - 8;
    auto accent = accentOf (*this);
    g.setColour (accent);
    g.fillRoundedRectangle (5, y + 5, 12, 12, 3);
    g.setColour (colours::coral);
    g.fillRoundedRectangle (0, y, 12, 12, 3);
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 18));
    g.drawText ("Beatbench", 26, 0, getWidth() - 26, getHeight(), juce::Justification::centredLeft, false);
}
} // namespace bb::ui
