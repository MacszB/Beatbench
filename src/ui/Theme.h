#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The web app's look (style.css tokens, plan "Native UI > Look") as one shared look-and-feel.
namespace bb::ui
{
namespace colours
{
inline const juce::Colour bg0 { 0xff171a20 }, bg1 { 0xff1d2128 }, bg2 { 0xff242932 }, bg3 { 0xff2c323d };
inline const juce::Colour line { 0xff353c48 }, ink { 0xffdfe3ea }, dim { 0xff929bad };
inline const juce::Colour coral { 0xffff7a85 }, sun { 0xfff0c66e };
inline const juce::Colour buttonTop { 0xff3a414e }, buttonBottom { 0xff323844 }, buttonBorder { 0xff485060 };
inline const juce::Colour lcdTop { 0xff0e1115 }, lcdBottom { 0xff14181d };
} // namespace colours

// CSS color-mix(in srgb, a p%, b): per-channel linear mix, as the web app shades its accent.
juce::Colour mix (juce::Colour a, float percentOfA, juce::Colour b);

// The embedded fonts: Inter (text) and Space Grotesk (logo, LCDs).
enum class Face { interRegular, interMedium, interSemiBold, groteskMedium, groteskBold };
juce::Typeface::Ptr typeface (Face face);
juce::Font font (Face face, float height);

class BeatbenchLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    BeatbenchLookAndFeel();

    // The accent (mint by default) and the shades the web app mixes from it.
    void setAccent (juce::Colour accent);
    juce::Colour accent() const noexcept { return accentColour; }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    // text never squashed (JUCE squeezes it to 70% by default): it wraps onto the lines there is room for,
    // and ends with an ellipsis only when there is none
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos, juce::Slider::SliderStyle,
                           juce::Slider&) override;

private:
    juce::Colour accentColour { 0xff5fd6bd };
};
// the rounded panel a group of controls sits on (Settings' cards), drawn around area
void drawCard (juce::Graphics& g, juce::Rectangle<int> area);
// an empty view's hint: a quiet pill near the top of area, saying how to start (it never takes clicks)
void drawEmptyHint (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text);
} // namespace bb::ui
