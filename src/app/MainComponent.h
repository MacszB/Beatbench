#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "app/SoundAbPanel.h"
#include "engine/AudioEngine.h"
#include "ui/Toolbar.h"

#include <memory>

namespace bb
{
// Phase 0 content: device info, Audio settings dialog, 440 Hz test tone and a
// peak meter. Replaced by the real workspace in Phase 3.
class MainComponent final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void initialiseAudio();
    void saveDeviceState();
    void showAudioSettings();
    void updateDeviceLabel();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    juce::AudioDeviceManager deviceManager;
    AudioEngine engine;

    juce::Label deviceLabel;
    juce::TextButton settingsButton { "Audio settings..." };
    juce::ToggleButton toneButton { "Play 440 Hz test tone (-12 dBFS)" };
    float meterLevel = 0.0f;
    juce::Rectangle<int> meterArea;
    std::unique_ptr<SoundAbPanel> abPanel;
    ui::Toolbar toolbar;
    float selfTestPeak = 0.0f; // --ab-selftest: the loudest output while it plays

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace bb
