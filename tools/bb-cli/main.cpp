// bb-cli: Beatbench's headless command-line tool.
// Phase 0 commands: version, tone. Later phases add render, render-sounds, compare.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "engine/AudioEngine.h"
#include "io/WavWriter.h"

#include <atomic>
#include <iostream>

namespace
{
void printUsage()
{
    std::cout << "bb-cli " BB_VERSION_STRING "\n"
                 "Usage:\n"
                 "  bb-cli version\n"
                 "  bb-cli tone <out.wav> [--seconds S] [--rate HZ]\n"
                 "      Renders the 440 Hz test tone through the engine to a 24-bit WAV.\n"
                 "  bb-cli devices\n"
                 "      Lists the audio driver types and their devices.\n"
                 "  bb-cli play-tone [--type ASIO] [--device NAME] [--seconds S] [--rate HZ] [--buffer N] [--inputs N]\n"
                 "      Plays the test tone live through a device and reports what happened.\n"
                 "      Default device: the first whose name contains Yamaha or Steinberg.\n";
}

double getOption (const juce::StringArray& args, const juce::String& name, double fallback);

juce::String getStringOption (const juce::StringArray& args, const juce::String& name, const juce::String& fallback)
{
    const auto i = args.indexOf (name);
    return (i >= 0 && i + 1 < args.size()) ? args[i + 1] : fallback;
}

int runDevices()
{
    juce::ScopedJuceInitialiser_GUI juceInit; // COM and the message manager, which ASIO needs
    juce::AudioDeviceManager manager;
    juce::OwnedArray<juce::AudioIODeviceType> types;
    manager.createAudioDeviceTypes (types);

    for (auto* type : types)
    {
        type->scanForDevices();
        std::cout << type->getTypeName() << "\n";
        for (auto& name : type->getDeviceNames (false))
            std::cout << "  out: " << name << "\n";
        if (type->hasSeparateInputsAndOutputs())
            for (auto& name : type->getDeviceNames (true))
                std::cout << "  in:  " << name << "\n";
    }
    return 0;
}

// Prints JUCE log messages (for example the ASIO driver log of a BB_ASIO_DEBUG build).
struct StderrLogger final : juce::Logger
{
    void logMessage (const juce::String& message) override { std::cerr << message << "\n"; }
};

// Forwards to the engine and records what the driver did, for the report.
struct MonitoringCallback final : juce::AudioIODeviceCallback
{
    explicit MonitoringCallback (bb::AudioEngine& e) : engine (e) {}

    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override
    {
        engine.audioDeviceIOCallbackWithContext (in, numIn, out, numOut, numSamples, context);
        callbacks.fetch_add (1);
        samples.fetch_add (numSamples);
        const auto peak = engine.getOutputPeak();
        if (peak > maxPeak.load())
            maxPeak.store (peak);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override { engine.audioDeviceAboutToStart (device); }
    void audioDeviceStopped() override { engine.audioDeviceStopped(); }
    void audioDeviceError (const juce::String& message) override { lastError = message; }

    bb::AudioEngine& engine;
    std::atomic<int> callbacks { 0 };
    std::atomic<juce::int64> samples { 0 };
    std::atomic<float> maxPeak { 0.0f };
    juce::String lastError; // written on the driver thread, read after stop()
};

int runPlayTone (const juce::StringArray& args)
{
    const auto typeName = getStringOption (args, "--type", "ASIO");
    auto deviceName = getStringOption (args, "--device", {});
    const auto seconds = getOption (args, "--seconds", 5.0);
    const auto rate = getOption (args, "--rate", 48000.0);
    const auto buffer = static_cast<int> (getOption (args, "--buffer", 0.0));

    if (seconds <= 0.0 || seconds > 60.0)
    {
        std::cerr << "--seconds must be between 0 and 60\n";
        return 2;
    }

    juce::ScopedJuceInitialiser_GUI juceInit;
    StderrLogger logger;
    juce::Logger::setCurrentLogger (&logger);
    const juce::ScopeGuard resetLogger { [] { juce::Logger::setCurrentLogger (nullptr); } };

    juce::AudioDeviceManager manager;
    juce::OwnedArray<juce::AudioIODeviceType> types;
    manager.createAudioDeviceTypes (types);

    juce::AudioIODeviceType* type = nullptr;
    for (auto* t : types)
        if (t->getTypeName().equalsIgnoreCase (typeName))
            type = t;
    if (type == nullptr)
    {
        std::cerr << "No driver type '" << typeName << "' in this build (try: bb-cli devices)\n";
        return 1;
    }

    type->scanForDevices();
    const auto names = type->getDeviceNames (false);
    if (deviceName.isEmpty())
    {
        for (auto& n : names)
            if (deviceName.isEmpty() && (n.containsIgnoreCase ("Yamaha") || n.containsIgnoreCase ("Steinberg")))
                deviceName = n;
        if (deviceName.isEmpty() && ! names.isEmpty())
            deviceName = names[0];
    }
    if (! names.contains (deviceName))
    {
        std::cerr << "No device '" << deviceName << "' for " << typeName << " (try: bb-cli devices)\n";
        return 1;
    }

    const auto inputName = type->hasSeparateInputsAndOutputs() ? juce::String() : deviceName;
    std::unique_ptr<juce::AudioIODevice> device (type->createDevice (deviceName, inputName));
    if (device == nullptr)
    {
        std::cerr << "Could not create the device\n";
        return 1;
    }

    {
        juce::StringArray rates, sizes;
        for (auto r : device->getAvailableSampleRates())
            rates.add (juce::String (r, 0));
        for (auto b : device->getAvailableBufferSizes())
            sizes.add (juce::String (b));
        std::cout << "Offers:  rates [" << rates.joinIntoString (", ") << "], buffers [" << sizes.joinIntoString (", ")
                  << "], default buffer " << device->getDefaultBufferSize()
                  << ", outputs [" << device->getOutputChannelNames().joinIntoString (", ") << "]\n";
    }

    juce::BigInteger inputs, outputs;
    outputs.setRange (0, 2, true);
    if (const auto numInputs = static_cast<int> (getOption (args, "--inputs", 0.0)); numInputs > 0)
        inputs.setRange (0, numInputs, true);
    const auto bufferSize = buffer > 0 ? buffer : device->getDefaultBufferSize();
    auto error = device->open (inputs, outputs, rate, bufferSize);
    if (error.isNotEmpty())
    {
        // Some ASIO drivers (Yamaha Steinberg USB) answer a sample-rate change with
        // kAsioResetRequest and refuse to create buffers until reset. JUCE resets on a
        // message-thread timer, which a console tool never runs: retry once instead.
        // A reset means unloading and reloading the driver, so the retry uses a fresh
        // device object; the hardware is at the new rate by now, so it needs no reset.
        std::cout << "First open failed (" << error << "), reloading the driver and retrying once...\n";
        device.reset();
        juce::Thread::sleep (600);
        device.reset (type->createDevice (deviceName, inputName));
        error = device != nullptr ? device->open (inputs, outputs, rate, bufferSize)
                                  : juce::String ("Could not create the device");
    }
    if (error.isNotEmpty())
    {
        std::cerr << "Opening the device failed: " << error << "\n";
        return 1;
    }

    const auto sr = device->getCurrentSampleRate();
    const auto bs = device->getCurrentBufferSizeSamples();
    std::cout << "Driver:  " << device->getTypeName() << "\n"
              << "Device:  " << device->getName() << "\n"
              << "Rate:    " << sr << " Hz\n"
              << "Buffer:  " << bs << " samples (" << juce::String (1000.0 * bs / sr, 1) << " ms)\n"
              << "Latency: out " << juce::String (1000.0 * device->getOutputLatencyInSamples() / sr, 1) << " ms\n"
              << "Playing 440 Hz at -12 dBFS for " << seconds << " s...\n";

    bb::AudioEngine engine;
    engine.setTestToneEnabled (true);
    MonitoringCallback monitor (engine);
    device->start (&monitor);
    juce::Thread::sleep (static_cast<int> (seconds * 1000.0));
    device->stop();
    device->close();

    const auto expected = seconds * sr;
    const auto played = static_cast<double> (monitor.samples.load());
    std::cout << "Callbacks: " << monitor.callbacks.load() << ", samples: " << monitor.samples.load()
              << " (" << juce::String (100.0 * played / expected, 1) << "% of real time)\n"
              << "Peak:    " << juce::String (juce::Decibels::gainToDecibels (monitor.maxPeak.load(), -100.0f), 2) << " dBFS\n";
    if (monitor.lastError.isNotEmpty())
        std::cout << "Driver error: " << monitor.lastError << "\n";

    const bool ok = monitor.callbacks.load() > 0 && played > 0.9 * expected && monitor.lastError.isEmpty();
    std::cout << (ok ? "OK" : "PROBLEM: the driver did not run at real time") << "\n";
    return ok ? 0 : 1;
}

double getOption (const juce::StringArray& args, const juce::String& name, double fallback)
{
    const auto i = args.indexOf (name);
    return (i >= 0 && i + 1 < args.size()) ? args[i + 1].getDoubleValue() : fallback;
}

int runTone (const juce::StringArray& args)
{
    if (args.size() < 2)
    {
        printUsage();
        return 2;
    }

    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (args[1]);
    const auto seconds = getOption (args, "--seconds", 2.0);
    const auto rate = getOption (args, "--rate", 48000.0);

    if (seconds <= 0.0 || seconds > 600.0 || rate < 8000.0 || rate > 384000.0)
    {
        std::cerr << "Out-of-range option\n";
        return 2;
    }

    // Offline: render through the same engine class the app uses.
    bb::AudioEngine engine;
    engine.prepare (rate);
    engine.setTestToneEnabled (true);

    const auto total = static_cast<int> (seconds * rate);
    juce::AudioBuffer<float> buffer (2, total);
    constexpr int block = 512;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        float* chans[2] = { buffer.getWritePointer (0, pos), buffer.getWritePointer (1, pos) };
        engine.renderBlock (chans, 2, n);
    }

    if (auto r = bb::io::writeWav (out, buffer, rate, 24); r.failed())
    {
        std::cerr << r.getErrorMessage() << "\n";
        return 1;
    }

    std::cout << "Wrote " << out.getFullPathName() << " (" << seconds << " s, " << rate << " Hz)\n";
    return 0;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    if (args.isEmpty() || args[0] == "help" || args[0] == "--help")
    {
        printUsage();
        return args.isEmpty() ? 2 : 0;
    }

    if (args[0] == "version" || args[0] == "--version")
    {
        std::cout << "bb-cli " BB_VERSION_STRING " (" << juce::SystemStats::getJUCEVersion() << ")\n";
        return 0;
    }

    if (args[0] == "tone")
        return runTone (args);

    if (args[0] == "devices")
        return runDevices();

    if (args[0] == "play-tone")
        return runPlayTone (args);

    std::cerr << "Unknown command: " << args[0] << "\n";
    printUsage();
    return 2;
}
