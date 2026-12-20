// bb-cli: Beatbench's headless command-line tool.
// Phase 0 commands: version, tone. Later phases add render, render-sounds, compare.

#include <juce_core/juce_core.h>

#include "engine/AudioEngine.h"
#include "io/WavWriter.h"

#include <iostream>

namespace
{
void printUsage()
{
    std::cout << "bb-cli " BB_VERSION_STRING "\n"
                 "Usage:\n"
                 "  bb-cli version\n"
                 "  bb-cli tone <out.wav> [--seconds S] [--rate HZ]\n"
                 "      Renders the 440 Hz test tone through the engine to a 24-bit WAV.\n";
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

    std::cerr << "Unknown command: " << args[0] << "\n";
    printUsage();
    return 2;
}
