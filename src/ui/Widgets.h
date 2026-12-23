#pragma once

#include "ui/Theme.h"

#include <functional>

// Shared widgets of the web app's toolbar and windows (plan "Native UI > Windows and dialogs"),
// drawn from style.css: .lcd, .knob, .mm (meter), .tb (toolbar button with an icon), .psw
// (Pat/Song switch) and .logo.
namespace bb::ui
{
// .lcd: dark gradient well, mint Space Grotesk text, optional small unit (Inter 600 13px).
class Lcd : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setText (const juce::String& main, const juce::String& unit = {});
    void setFontHeight (float h) { fontHeight = h; repaint(); }
    void setJustification (juce::Justification j) { justification = j; repaint(); }
    const juce::String& getText() const noexcept { return text; }
    void paint (juce::Graphics&) override;

private:
    juce::String text, small;
    float fontHeight = 17.0f;
    juce::Justification justification = juce::Justification::centredLeft;
};

// The tempo LCD: drag up or down, scroll, or double-click to type (index.html #tempo).
class TempoLcd final : public Lcd
{
public:
    std::function<void (double)> onChange;
    void setBpm (double bpm);
    double bpm() const noexcept { return value; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void change (double v);
    double value = 120, dragStart = 120;
};

// .knob: a rotary slider; drag up or down (Shift for fine), double-click resets.
class Knob final : public juce::Slider
{
public:
    Knob (double min, double max, double def, const juce::String& label);
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void setMouseDragSensitivity (int s) { normalSensitivity = s; juce::Slider::setMouseDragSensitivity (s); }
    // shell.js: the hint over a knob is its name, its value and how to change it (plus its own tooltip)
    juce::String getTooltip() override;
    // the web app's parameter key (B.PR: vol, pan, eq0, tune, ...): how its value reads ("centered", "+3.0 dB")
    void setKey (const juce::String& k) { key = k; }
    static juce::String format (const juce::String& key, double v); // shell.js fmt

private:
    int normalSensitivity = 200;
    juce::String key;
};

// .mm: two thin level bars (left, right) with the web app's green-to-coral gradient.
class StereoMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setLevels (float left, float right); // linear peak
    void paint (juce::Graphics&) override;

private:
    float l = 0, r = 0;
};

// .tb with an SVG icon from index.html (or a text label for .tb.txt). A toolbar button that opens
// a window can show the pinned dot.
class IconButton final : public juce::Button
{
public:
    IconButton (const juce::String& name, const juce::String& svgMarkup);
    void setPinnedDot (bool on) { pinned = on; repaint(); }
    void setAccentFill (bool on) { accentFill = on; repaint(); } // #play.on: coral
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    void clicked (const juce::ModifierKeys& m) override { lastClick = m; }
    juce::ModifierKeys lastClick; // the keys and mouse button of the last click (right/Shift-click pins)

private:
    std::unique_ptr<juce::Drawable> icon;
    bool pinned = false, accentFill = false;
};

// .psw: the Pat / Song switch.
class ModeSwitch final : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (bool song)> onChange;
    void setSong (bool song);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    bool songMode = false;
};

// A few choices side by side in one rounded control, the chosen one lit (as Settings' .seg), filling its width.
class ChoiceSwitch final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ChoiceSwitch (juce::StringArray choices);
    std::function<void (int)> onChange;
    void setChosen (int i) { chosen = i; repaint(); }
    int getChosen() const noexcept { return chosen; }
    void setDots (std::vector<bool> on) { if (on != dots) { dots = std::move (on); repaint(); } } // a dot by a choice: something is set there
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> cell (int i) const;
    int at (juce::Point<int> p) const;
    juce::StringArray names;
    int chosen = 0, hover = -1;
    std::vector<bool> dots;
};

// .logo: the coral square with its mint shadow, and the name in Space Grotesk 700 18px.
class Logo final : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};
} // namespace bb::ui
