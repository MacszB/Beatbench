#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "app/SoundAbPanel.h"
#include "engine/AudioEngine.h"
#include "ui/AssistantDock.h"
#include "ui/Browser.h"
#include "ui/Toolbar.h"
#include "ui/Workspace.h"

#include <memory>

namespace bb
{
// The debug view (Help > Debug): device info, Audio settings, the test tone, a peak meter and
// the sound A/B panel. It lives in its own window.
class DebugView final : public juce::Component
{
public:
    explicit DebugView (AudioEngine& engine);
    std::function<void()> onAudioSettings;
    void setDeviceText (const juce::String& t) { deviceLabel.setText (t, juce::dontSendNotification); }
    void setMeter (float level) { meterLevel = level; repaint (meterArea); }
    SoundAbPanel& ab() { return *abPanel; }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    AudioEngine& engine;
    juce::Label deviceLabel;
    juce::TextButton settingsButton { "Audio settings..." };
    juce::ToggleButton toneButton { "Play 440 Hz test tone (-12 dBFS)" };
    float meterLevel = 0.0f;
    juce::Rectangle<int> meterArea;
    std::unique_ptr<SoundAbPanel> abPanel;
};

// The app's main view: the toolbar over the workspace of floating windows (plan "Native UI").
class MainComponent final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void initialiseAudio();
    void showDebug();
    void showHelpMenu();
    void windowButton (const juce::String& id, bool pin);
    void updatePinDots();
    void setSidePanels (bool browserOn, bool assistantOn);
    void saveUiState() const;
    void previewSound (const juce::String& id);
    void saveDeviceState();
    void showAudioSettings();
    void updateDeviceLabel();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    juce::AudioDeviceManager deviceManager;
    AudioEngine engine;

    float meterLevel = 0.0f;
    ui::Toolbar toolbar;
    ui::Workspace workspace;
    ui::Browser browser;
    ui::AssistantDock assistant;
    bool showBrowser = true, showAssistant = true;
    juce::var project; // the open project (the web app opens its demo song)
    DebugView debugView { engine };
    std::unique_ptr<juce::DocumentWindow> debugWindow;
    float selfTestPeak = 0.0f; // --ab-selftest: the loudest output while it plays

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace bb
