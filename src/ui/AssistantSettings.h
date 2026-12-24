#pragma once

#include "assistant/OfflineAi.h"
#include "assistant/Providers.h"
#include "model/Settings.h"
#include "ui/Theme.h"

#include <functional>
#include <thread>

// Settings > Assistant: which provider answers (Built-in helper, Gemini, Claude, Local model), its key
// (kept in Windows Credential Manager, never in the settings), the model, Test connection, the
// Gemini key helper and the providers' terms (plan: Settings > Assistant, Keys and privacy).
namespace bb::ui
{
// the provider from the settings and the stored key; null for the built-in helper
std::unique_ptr<assistant::Provider> providerFromSettings (const model::Settings& settings);
juce::String providerNameFromSettings (const model::Settings& settings); // empty for the built-in helper
juce::String keyName (const juce::String& kind);                         // its name in the key store

class AssistantSettings final : public juce::Component, private juce::Timer
{
public:
    explicit AssistantSettings (model::Settings& settings);
    ~AssistantSettings() override;
    std::function<void()> onChange; // the provider or its key changed
    int idealHeight() const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuild();
    void saveKey();
    juce::String kind() const;

    model::Settings& settings;
    juce::ComboBox providerBox;
    juce::TextEditor keyEdit, modelEdit, urlEdit;
    juce::TextButton saveKeyButton { "Save key" }, testButton { "Test connection" }, removeButton { "Remove key" }, getKeyButton { "Open Google AI Studio" },
        consoleButton { "Open the Claude Console" };
    juce::HyperlinkButton terms, privacy;
    juce::SharedResourcePointer<assistant::OfflineAiHome> offline;
    juce::TextButton downloadButton, forgetButton { "Delete it" };
    juce::ToggleButton cardToggle { "Use the graphics card (much faster on most PCs)" };
    juce::String offlineState() const;
    bool wasDownloading = false;
    juce::String status, keyState;
    juce::Colour statusColour;
    std::thread tester;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> testing { false };
    juce::String testResult;
    bool testDone = false;
    juce::CriticalSection lock;
};
} // namespace bb::ui
