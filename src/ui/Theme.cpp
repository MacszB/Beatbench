#include "ui/Theme.h"

#include <set>
#include <typeinfo>

#include <FontData.h>

namespace bb::ui
{
juce::Colour mix (juce::Colour a, float p, juce::Colour b)
{
    const float t = juce::jlimit (0.0f, 1.0f, p / 100.0f);
    return juce::Colour::fromFloatRGBA (a.getFloatRed() * t + b.getFloatRed() * (1 - t), a.getFloatGreen() * t + b.getFloatGreen() * (1 - t),
                                        a.getFloatBlue() * t + b.getFloatBlue() * (1 - t), a.getFloatAlpha() * t + b.getFloatAlpha() * (1 - t));
}

juce::Typeface::Ptr typeface (Face face)
{
    static const juce::Typeface::Ptr faces[] = {
        juce::Typeface::createSystemTypefaceFor (FontData::InterRegular_ttf, FontData::InterRegular_ttfSize),
        juce::Typeface::createSystemTypefaceFor (FontData::InterMedium_ttf, FontData::InterMedium_ttfSize),
        juce::Typeface::createSystemTypefaceFor (FontData::InterSemiBold_ttf, FontData::InterSemiBold_ttfSize),
        juce::Typeface::createSystemTypefaceFor (FontData::SpaceGroteskMedium_ttf, FontData::SpaceGroteskMedium_ttfSize),
        juce::Typeface::createSystemTypefaceFor (FontData::SpaceGroteskBold_ttf, FontData::SpaceGroteskBold_ttfSize),
    };
    return faces[static_cast<int> (face)];
}

juce::Font font (Face face, float height) { return juce::Font (juce::FontOptions (typeface (face)).withHeight (height)); }

BeatbenchLookAndFeel::BeatbenchLookAndFeel()
{
    using namespace colours;
    setColour (juce::ResizableWindow::backgroundColourId, bg0);
    setColour (juce::DocumentWindow::backgroundColourId, bg0);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::ToggleButton::tickColourId, accentColour);
    setColour (juce::TextEditor::backgroundColourId, bg1);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, accentColour);
    setColour (juce::ListBox::backgroundColourId, bg2);
    setColour (juce::PopupMenu::backgroundColourId, bg2);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, mix (accentColour, 22, bg2));
    setColour (juce::PopupMenu::highlightedTextColourId, ink);
    setColour (juce::ScrollBar::thumbColourId, bg3.brighter (0.25f));
    setColour (juce::TooltipWindow::backgroundColourId, bg3);
    setColour (juce::TooltipWindow::textColourId, ink);
    setColour (juce::TooltipWindow::outlineColourId, line);
    setColour (juce::ComboBox::backgroundColourId, bg1);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::Slider::thumbColourId, accentColour);
    setColour (juce::Slider::rotarySliderFillColourId, accentColour);
    setColour (juce::Slider::trackColourId, bg3);
    setAccent (accentColour);
}

void BeatbenchLookAndFeel::setAccent (juce::Colour a)
{
    accentColour = a;
    setColour (juce::ToggleButton::tickColourId, a);
    setColour (juce::TextEditor::focusedOutlineColourId, a);
    setColour (juce::Slider::thumbColourId, a);
    setColour (juce::Slider::rotarySliderFillColourId, a);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, mix (a, 22, colours::bg2));
}

juce::Typeface::Ptr BeatbenchLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    // Inter for every default font; bold asks for SemiBold (the web app's 600)
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() || f.getTypefaceName().isEmpty())
        return typeface (f.isBold() ? Face::interSemiBold : Face::interRegular);
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void BeatbenchLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down)
{
    // buttons side by side (same row, at most 2 px apart) read as one group, as the settings' option
    // controls: the sides they share are square, the group's ends round
    bool joinL = false, joinR = false;
    if (auto* parent = b.getParentComponent(); parent != nullptr && dynamic_cast<juce::TextButton*> (&b) != nullptr)
    {
        const auto m = b.getBounds();
        for (auto* c : parent->getChildren())
            if (c != &b && c->isVisible() && dynamic_cast<juce::TextButton*> (c) != nullptr)
            {
                const auto o = c->getBounds();
                if (o.getY() != m.getY() || o.getHeight() != m.getHeight())
                    continue;
                joinL = joinL || (o.getRight() <= m.getX() && m.getX() - o.getRight() <= 2);
                joinR = joinR || (o.getX() >= m.getRight() && o.getX() - m.getRight() <= 2);
            }
    }
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float cr = 7.0f;
    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), cr, cr, ! joinL, ! joinR, ! joinL, ! joinR);
    const bool on = b.getToggleState();
    if (on)
    {
        // chosen: the accent's tint and outline (the settings' look)
        g.setColour (mix (accentColour, 24, colours::bg1));
        g.fillPath (shape);
        if (highlighted && ! down)
        {
            g.setColour (juce::Colours::white.withAlpha (.05f));
            g.fillPath (shape);
        }
        g.setColour (accentColour.withAlpha (.65f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
    }
    else
    {
        // a soft raised face: a light top edge, a flat fill, a quiet border
        auto top = colours::buttonTop, bottom = colours::buttonBottom;
        const bool primary = b.getProperties().contains ("primary"); // the window's main step: in the accent
        if (primary)
        {
            top = mix (accentColour, 58, colours::bg1);
            bottom = mix (accentColour, 48, colours::bg1);
        }
        if (highlighted && ! down)
        {
            top = top.brighter (0.1f);
            bottom = bottom.brighter (0.1f);
        }
        if (down)
            std::swap (top, bottom);
        g.setGradientFill (juce::ColourGradient (top, 0, r.getY(), bottom, 0, r.getBottom(), false));
        g.fillPath (shape);
        g.setColour ((primary ? accentColour : colours::buttonBorder).withAlpha (highlighted ? 1.0f : .8f));
        g.strokePath (shape, juce::PathStrokeType (1.0f));
        if (! down)
        {
            g.setColour (juce::Colours::white.withAlpha (.05f));
            g.drawHorizontalLine (static_cast<int> (r.getY()) + 1, r.getX() + (joinL ? 0.0f : cr), r.getRight() - (joinR ? 0.0f : cr));
        }
    }
    if (! b.isEnabled())
    {
        g.setColour (colours::bg0.withAlpha (0.45f));
        g.fillPath (shape);
    }
}

juce::Font BeatbenchLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return font (Face::interMedium, juce::jmin (14.0f, buttonHeight * 0.5f));
}

namespace
{
// self-test runs list every text drawn cut short (%TEMP%\beatbench-cut.txt), to find them all
void noteCut (const juce::Component& c, const juce::String& text, const juce::Font& f, juce::Rectangle<int> area, int lines)
{
    static const bool on = juce::JUCEApplicationBase::getCommandLineParameters().contains ("-selftest");
    if (! on || text.isEmpty() || juce::GlyphArrangement::getStringWidth (f, text) <= static_cast<float> (area.getWidth() * lines) + .5f)
        return;
    juce::String where;
    for (auto* p = c.getParentComponent(); p != nullptr && where.length() < 200; p = p->getParentComponent())
        where << " < " << typeid (*p).name();
    static std::set<juce::String> seen;
    const auto line = "\"" + text + "\" in " + juce::String (area.getWidth()) + " px" + where;
    if (seen.insert (line).second)
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-cut.txt").appendText (line + "\n");
}
} // namespace

void BeatbenchLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    g.fillAll (label.findColour (juce::Label::backgroundColourId));
    const float alpha = label.isEnabled() ? 1.0f : 0.5f;
    if (! label.isBeingEdited())
    {
        const auto f = getLabelFont (label);
        g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (alpha));
        g.setFont (f);
        const auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());
        const int lines = juce::jmax (1, static_cast<int> (static_cast<float> (area.getHeight()) / f.getHeight()));
        noteCut (label, label.getText(), f, area, lines);
        g.drawFittedText (label.getText(), area, label.getJustificationType(), lines, 1.0f);
        g.setColour (label.findColour (juce::Label::outlineColourId).withMultipliedAlpha (alpha));
    }
    else if (label.isEnabled())
        g.setColour (label.findColour (juce::Label::outlineColourId));
    g.drawRect (label.getLocalBounds());
}

void BeatbenchLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    auto f = getTextButtonFont (button, button.getHeight());
    g.setColour (button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
    const int indent = juce::jmin (8, 2 + juce::jmin (button.getHeight(), button.getWidth()) / 4);
    const auto area = button.getLocalBounds().reduced (indent, 1);
    if (area.getWidth() <= 0)
        return;
    const auto text = button.getButtonText();
    // never smaller: two lines at full size when the button is tall enough and the words wrap, else one
    // line (an ellipsis if it must; such buttons are made wide enough instead)
    g.setFont (f);
    const bool twoLines = juce::GlyphArrangement::getStringWidth (f, text) > static_cast<float> (area.getWidth()) && text.trim().containsChar (' ')
                          && static_cast<float> (area.getHeight()) >= f.getHeight() * 2.0f;
    noteCut (button, text, f, area, twoLines ? 2 : 1);
    g.drawFittedText (text, area, juce::Justification::centred, twoLines ? 2 : 1, 1.0f);
}

void BeatbenchLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&)
{
    // a knob: dark cap, a value arc in the accent, a pointer
    const auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y), static_cast<float> (w), static_cast<float> (h)).reduced (2);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, radius - 1.5f, radius - 1.5f, 0, start, end, true);
    value.addCentredArc (c.x, c.y, radius - 1.5f, radius - 1.5f, 0, start, angle, true);
    g.setColour (colours::bg0);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accentColour);
    g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float cap = radius - 5;
    g.setGradientFill (juce::ColourGradient (colours::buttonTop, c.x, c.y - cap, colours::buttonBottom, c.x, c.y + cap, false));
    g.fillEllipse (c.x - cap, c.y - cap, cap * 2, cap * 2);
    g.setColour (colours::buttonBorder);
    g.drawEllipse (c.x - cap, c.y - cap, cap * 2, cap * 2, 1.0f);
    g.setColour (colours::ink);
    const auto tip = c.getPointOnCircumference (cap - 2, angle), base = c.getPointOnCircumference (cap * 0.35f, angle);
    g.drawLine ({ base, tip }, 2.0f);
}

void BeatbenchLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                             juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearVertical && style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }
    // a fader: a thin track, the accent below the cap, a raised cap
    const bool vertical = style == juce::Slider::LinearVertical;
    const auto r = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y), static_cast<float> (w), static_cast<float> (h));
    const auto track = vertical ? r.withSizeKeepingCentre (4, r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), 4);
    g.setColour (colours::bg0);
    g.fillRoundedRectangle (track, 2);
    g.setColour (accentColour.withAlpha (0.8f));
    g.fillRoundedRectangle (vertical ? track.withTop (pos) : track.withRight (pos), 2);
    const auto cap = vertical ? juce::Rectangle<float> (r.getCentreX() - 11, pos - 6, 22, 12) : juce::Rectangle<float> (pos - 6, r.getCentreY() - 11, 12, 22);
    g.setGradientFill (juce::ColourGradient (colours::buttonTop, 0, cap.getY(), colours::buttonBottom, 0, cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 3);
    g.setColour (colours::buttonBorder);
    g.drawRoundedRectangle (cap, 3, 1);
}
void drawEmptyHint (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text)
{
    const auto f = font (Face::interRegular, 13);
    const int w = std::min (area.getWidth() - 24, static_cast<int> (juce::GlyphArrangement::getStringWidth (f, text)) + 32);
    if (w < 120 || area.getHeight() < 60)
        return;
    const auto pill = juce::Rectangle<int> (area.getCentreX() - w / 2, area.getY() + std::min (60, area.getHeight() / 4), w, 34).toFloat();
    g.setColour (juce::Colour (0xe0151820));
    g.fillRoundedRectangle (pill, 17);
    g.setColour (juce::Colour (0xff3a4150));
    g.drawRoundedRectangle (pill.reduced (.5f), 17, 1);
    g.setColour (juce::Colour (0xffb8c0cc));
    g.setFont (f);
    g.drawFittedText (text, pill.toNearestInt().reduced (14, 0), juce::Justification::centred, 1, 1.0f);
}
void drawCard (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto r = area.toFloat();
    g.setColour (colours::bg2.withAlpha (.55f));
    g.fillRoundedRectangle (r, 10);
    g.setColour (colours::line.withAlpha (.7f));
    g.drawRoundedRectangle (r.reduced (.5f), 10, 1);
}
} // namespace bb::ui
