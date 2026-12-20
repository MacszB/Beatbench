#pragma once

#include "ui/Theme.h"

#include <functional>

// The assistant dock on the right (index.html <aside id="assist">, 344 px): its header with the
// mode chip, Clear and close, the message area and the input with Send. A placeholder until the
// assistant itself arrives in Phase 7: the input is there, Send explains that.
namespace bb::ui
{
class AssistantDock final : public juce::Component
{
public:
    static constexpr int width = 344;
    AssistantDock();
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void send();
    juce::TextButton clearButton { "Clear" }, closeButton { juce::CharPointer_UTF8 ("\xc3\x97") }, sendButton { "Send" };
    juce::TextEditor input;
    juce::String reply;
};
} // namespace bb::ui
