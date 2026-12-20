#include "app/MainComponent.h"

#include "platform/AppPaths.h"

namespace bb
{
namespace
{
// Colour tokens from style.css (plan: Native UI > Look). The full
// BeatbenchLookAndFeel arrives in Phase 3.
const juce::Colour bg0 { 0xff171a20 };
const juce::Colour bg2 { 0xff242932 };
const juce::Colour line { 0xff353c48 };
const juce::Colour ink { 0xffdfe3ea };
const juce::Colour dim { 0xff929bad };
const juce::Colour mint { 0xff5fd6bd };
const juce::Colour coral { 0xffff7a85 };

constexpr auto deviceStateFile = "audio-device.xml";
} // namespace

MainComponent::MainComponent()
{
    deviceLabel.setColour (juce::Label::textColourId, dim);
    deviceLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (deviceLabel);

    settingsButton.onClick = [this] { showAudioSettings(); };
    addAndMakeVisible (settingsButton);

    toneButton.setColour (juce::ToggleButton::textColourId, ink);
    toneButton.setColour (juce::ToggleButton::tickColourId, mint);
    toneButton.onClick = [this] { engine.setTestToneEnabled (toneButton.getToggleState()); };
    addAndMakeVisible (toneButton);
    abPanel = std::make_unique<SoundAbPanel> (engine);
    addAndMakeVisible (*abPanel);
    addAndMakeVisible (toolbar);
    toolbar.onSettings = [this] { showAudioSettings(); }; // the Settings window comes with task 3
    toolbar.setHint ("Beatbench native: hover over anything to see what it does");

    // Beatbench.exe --ab-selftest <sound id>: play that sound's A/B through the open device, write
    // what happened to %TEMP%\beatbench-ab-selftest.txt and quit (a check without clicking).
    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
    if (const int i = args.indexOf ("--ab-selftest"); i >= 0 && i + 1 < args.size())
    {
        const auto id = args[i + 1];
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (2000, [self, id]
        {
            if (self == nullptr)
                return;
            self->selfTestPeak = 0.0f;
            const auto started = self->abPanel->selfTest (id);
            juce::Timer::callAfterDelay (2500, [self, started]
            {
                if (self == nullptr)
                    return;
                const auto report = started + "\npeak while playing: " + juce::String (self->selfTestPeak, 4) + "\nstill playing: "
                                  + juce::String (self->engine.isClipPlaying() ? "yes" : "no") + "\n";
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-ab-selftest.txt").replaceWithText (report);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    initialiseAudio();
    startTimerHz (30);
    setSize (1560, 900); // the toolbar needs about 1500 px (it wraps in the web app: to do)
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    deviceManager.removeAudioCallback (&engine);
    deviceManager.closeAudioDevice();
}

void MainComponent::initialiseAudio()
{
    const auto stateFile = platform::getAppDataFile (deviceStateFile);
    std::unique_ptr<juce::XmlElement> saved;
    if (stateFile.existsAsFile())
        saved = juce::XmlDocument::parse (stateFile);

    // Default sample rate 48 kHz; the device's own rate wins (plan: Open decisions).
    juce::AudioDeviceManager::AudioDeviceSetup preferred;
    preferred.sampleRate = 48000.0;

    auto error = deviceManager.initialise (2, 2, saved.get(), true, {}, saved != nullptr ? nullptr : &preferred);
    juce::AudioDeviceManager::AudioDeviceSetup firstRunSetup;

    // First run: prefer the Steinberg/Yamaha ASIO driver (UR22mkII) when the
    // build has ASIO and the driver is installed; otherwise stay on WASAPI.
    if (saved == nullptr)
    {
        for (auto* type : deviceManager.getAvailableDeviceTypes())
        {
            if (type->getTypeName() != "ASIO")
                continue;

            type->scanForDevices();
            for (auto& name : type->getDeviceNames())
            {
                if (name.containsIgnoreCase ("Yamaha") || name.containsIgnoreCase ("Steinberg"))
                {
                    deviceManager.setCurrentAudioDeviceType ("ASIO", true);
                    auto setup = deviceManager.getAudioDeviceSetup();
                    setup.outputDeviceName = name;
                    setup.inputDeviceName = name;
                    setup.sampleRate = 48000.0;
                    firstRunSetup = setup;
                    error = deviceManager.setAudioDeviceSetup (setup, true);
                    break;
                }
            }
        }
    }

    if (error.isNotEmpty())
    {
        DBG ("Audio device: " << error); // the label shows "No audio device open"
    }

    // Some ASIO drivers (Yamaha Steinberg USB, as on the UR22mkII) answer a
    // sample-rate change with kAsioResetRequest and refuse their buffers until the
    // driver is reloaded. AudioDeviceManager drops the failed device, so JUCE's own
    // reset timer never runs. Retry once with a fresh device: the hardware is at the
    // new rate by then, so no reset is needed. (bb-cli play-tone does the same.)
    if (error.isNotEmpty() && deviceManager.getCurrentAudioDeviceType() == "ASIO")
    {
        const auto requested = firstRunSetup;
        const bool hadSavedState = saved != nullptr;
        juce::Component::SafePointer<MainComponent> safeThis (this);
        juce::Timer::callAfterDelay (600, [safeThis, requested, hadSavedState]
        {
            if (safeThis == nullptr || safeThis->deviceManager.getCurrentAudioDevice() != nullptr)
                return;

            juce::String retryError;
            if (hadSavedState)
            {
                auto state = juce::XmlDocument::parse (platform::getAppDataFile (deviceStateFile));
                retryError = safeThis->deviceManager.initialise (2, 2, state.get(), true);
            }
            else
            {
                retryError = safeThis->deviceManager.setAudioDeviceSetup (requested, true);
            }

            if (retryError.isNotEmpty())
            {
                DBG ("Audio device retry: " << retryError);
            }
            safeThis->updateDeviceLabel();
        });
    }

    deviceManager.addAudioCallback (&engine);
    deviceManager.addChangeListener (this);
    if (deviceManager.getCurrentAudioDevice() != nullptr)
        saveDeviceState();
    updateDeviceLabel();
}

void MainComponent::saveDeviceState()
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (platform::getAppDataFile (deviceStateFile));
}

void MainComponent::showAudioSettings()
{
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager,
                                                                         0, 2,   // inputs
                                                                         2, 2,   // outputs
                                                                         true,   // MIDI inputs
                                                                         false,  // MIDI output
                                                                         true,   // stereo pairs
                                                                         false); // advanced options
    selector->setSize (520, 460);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector.release());
    options.dialogTitle = "Audio settings";
    options.dialogBackgroundColour = bg2;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.componentToCentreAround = this;
    options.launchAsync();
}

void MainComponent::updateDeviceLabel()
{
    juce::String text;
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        text << "Driver: " << device->getTypeName() << "\n"
             << "Device: " << device->getName() << "\n"
             << "Sample rate: " << juce::String (device->getCurrentSampleRate(), 0) << " Hz\n"
             << "Buffer: " << device->getCurrentBufferSizeSamples() << " samples ("
             << juce::String (1000.0 * device->getCurrentBufferSizeSamples() / device->getCurrentSampleRate(), 1)
             << " ms)\n"
             << "Output latency: " << juce::String (1000.0 * device->getOutputLatencyInSamples() / device->getCurrentSampleRate(), 1)
             << " ms";
    }
    else
    {
        text << "No audio device open. Use Audio settings to pick one.";
    }

    text << "\n\nASIO in this build: "
         << (JUCE_ASIO ? "yes, headers " BB_ASIO_SOURCE : "no (BB_ASIO=OFF, WASAPI only)");
    deviceLabel.setText (text, juce::dontSendNotification);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    updateDeviceLabel();
    saveDeviceState();
}

void MainComponent::timerCallback()
{
    const auto peak = engine.getOutputPeak();
    selfTestPeak = std::max (selfTestPeak, peak);
    meterLevel = std::max (peak, meterLevel * 0.85f);
    toolbar.setMeter (meterLevel, meterLevel);
    repaint (meterArea);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (bg0);

    g.setColour (dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Beatbench native " BB_VERSION_STRING " - Phase 3: UI shell (workspace and windows next)", getLocalBounds().reduced (24, 0).withTrimmedTop (toolbar.getBottom() + 8).withHeight (20), juce::Justification::centredRight);

    // Peak meter
    g.setColour (bg2);
    g.fillRoundedRectangle (meterArea.toFloat(), 4.0f);
    g.setColour (line);
    g.drawRoundedRectangle (meterArea.toFloat(), 4.0f, 1.0f);

    const auto db = juce::Decibels::gainToDecibels (meterLevel, -60.0f);
    const auto fraction = juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);
    auto bar = meterArea.reduced (3).toFloat();
    g.setColour (meterLevel > 0.98f ? coral : mint);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * fraction), 3.0f);

    g.setColour (ink);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (meterLevel > 0.0f ? juce::String (db, 1) + " dBFS" : juce::String ("silence"),
                meterArea.reduced (8, 0), juce::Justification::centredRight);
}

void MainComponent::resized()
{
    toolbar.setBounds (getLocalBounds().removeFromTop (50));
    auto area = getLocalBounds().withTrimmedTop (50).reduced (24, 12);
    area.removeFromTop (24);

    auto buttons = area.removeFromTop (32);
    settingsButton.setBounds (buttons.removeFromLeft (160));
    buttons.removeFromLeft (16);
    toneButton.setBounds (buttons.removeFromLeft (320));

    area.removeFromTop (16);
    meterArea = area.removeFromTop (28);
    area.removeFromTop (16);
    deviceLabel.setBounds (area.removeFromTop (110));
    area.removeFromTop (8);
    if (abPanel != nullptr)
        abPanel->setBounds (area.expanded (24, 0).withBottom (getHeight()));
}
} // namespace bb
