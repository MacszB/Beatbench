#include "ui/AssistantDock.h"

namespace bb::ui
{
AssistantDock::AssistantDock()
{
    clearButton.setTooltip ("Start a fresh conversation");
    clearButton.onClick = [this] { reply = {}; input.clear(); repaint(); };
    closeButton.setTooltip ("Close assistant");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    sendButton.onClick = [this] { send(); };
    input.setMultiLine (true, true);
    input.setReturnKeyStartsNewLine (false);
    input.onReturnKey = [this] { send(); };
    input.setTextToShowWhenEmpty (juce::CharPointer_UTF8 ("Ask anything, like \xe2\x80\x9cwhere is the mixer?\xe2\x80\x9d or \xe2\x80\x9cmake a trap beat\xe2\x80\x9d"),
                                  colours::dim);
    input.setFont (font (Face::interRegular, 14));
    input.setTitle ("Message the assistant");
    for (auto* c : std::initializer_list<juce::Component*> { &clearButton, &closeButton, &sendButton, &input })
        addAndMakeVisible (c);
}

void AssistantDock::send()
{
    if (input.getText().trim().isEmpty())
        return;
    reply = "The assistant comes in Phase 7 (plan: Assistant). Your message was not sent anywhere.";
    input.clear();
    repaint();
}

void AssistantDock::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (juce::Colour (0xff111418));
    g.drawVerticalLine (0, 0, static_cast<float> (getHeight()));
    // header: sparkle, "Assistant", the mode chip
    auto head = getLocalBounds().removeFromTop (50).reduced (12, 0);
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 15));
    g.drawText ("Assistant", head.withTrimmedLeft (2), juce::Justification::centredLeft, false);
    const auto chip = juce::Rectangle<float> (98, 16, 82, 20);
    g.setColour (colours::bg3);
    g.fillRoundedRectangle (chip, 10);
    g.setColour (colours::dim);
    g.setFont (font (Face::interMedium, 12));
    g.drawText ("Phase 7", chip, juce::Justification::centred, false);
    g.setColour (colours::line);
    g.drawHorizontalLine (50, 0, static_cast<float> (getWidth()));

    auto msgs = getLocalBounds().withTrimmedTop (62).withTrimmedBottom (110).reduced (14, 0);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 14));
    g.drawFittedText (reply.isNotEmpty() ? reply
                                         : juce::String ("Ask where things are, or for beats, chords and melodies. The assistant arrives in Phase 7; "
                                                         "this panel already opens, closes and keeps its place."),
                      msgs.removeFromTop (120), juce::Justification::topLeft, 6);
}

void AssistantDock::resized()
{
    auto head = getLocalBounds().removeFromTop (50).reduced (10, 12);
    closeButton.setBounds (head.removeFromRight (26));
    head.removeFromRight (6);
    clearButton.setBounds (head.removeFromRight (56));
    auto bottom = getLocalBounds().removeFromBottom (100).reduced (12);
    sendButton.setBounds (bottom.removeFromRight (64).removeFromBottom (32));
    bottom.removeFromRight (8);
    input.setBounds (bottom);
}
} // namespace bb::ui
