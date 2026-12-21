// bb-cli: Beatbench's headless command-line tool.
// Commands: version, tone, devices, play-tone, render, render-sound, golden-metrics,
// compare-sounds, compare-song.

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "engine/AudioEngine.h"
#include "engine/RenderOne.h"
#include "engine/SongRender.h"
#include "model/Project.h"
#include "io/Analysis.h"
#include "io/AudioImport.h"
#include "dsp/VocalDsp.h"
#include "dsp/PitchTrack.h"
#include "io/WavWriter.h"
#include "model/JsValue.h"

#include <atomic>
#include <map>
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
                 "      Default device: the first whose name contains Yamaha or Steinberg.\n"
                 "  bb-cli render <project.json|--demo> <out.wav> [--what song|loop|pattern] [--repeats N]\n"
                 "               [--no-tail] [--rate HZ] [--bits 16|24|32] [--seed N]\n"
                 "      Renders a project offline, as the web app's export (no MP3 yet).\n"
                 "  bb-cli compare-song <metrics.json> <project.json> [--seed N] [--wav out.wav]\n"
                 "      Renders the project natively as often as the browser did and compares both sides.\n"
                 "  bb-cli render-sound <type> <out.wav|out.f32> [--rate HZ] [--pitch MIDI] [--tone T] [--seed N]\n"
                 "      One sound on its own, as the web app's renderOne (no mixer).\n"
                 "  bb-cli golden-metrics <dir-of-.f32> <out.json> [--rate HZ]\n"
                 "      Measures browser renders (from tools/render-reference.html) for the golden check.\n"
                 "  bb-cli compare-sounds <metrics.json> [--wav-dir DIR]\n"
                 "      Renders each sound natively and compares: 5 ms loudness within 1.5 dB,\n"
                 "      spectral centroid within 10%, tail within 5%. Exit 1 if any fails.\n";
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
bb::engine::RenderOneOptions renderOptions (const juce::StringArray& args, double rate)
{
    bb::engine::RenderOneOptions o;
    o.sampleRate = rate;
    if (args.contains ("--pitch"))
        o.pitch = getOption (args, "--pitch", 60);
    o.tone = getOption (args, "--tone", .6);
    o.seed = static_cast<unsigned> (getOption (args, "--seed", 1));
    o.start = getOption (args, "--start", .01);
    o.velocity = getOption (args, "--vel", .85);
    return o;
}

bool loadProject (const juce::String& arg, juce::var& project)
{
    if (arg == "--demo")
    {
        project = bb::model::demo();
        return true;
    }
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (arg);
    bb::model::ProjectFile pf;
    if (auto r = bb::model::readProjectText (file.loadFileAsString(), pf); r.failed())
    {
        std::cerr << file.getFullPathName() << ": " << r.getErrorMessage() << "\n";
        return false;
    }
    project = pf.project;
    return true;
}

int runRender (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        printUsage();
        return 2;
    }
    juce::var project;
    if (! loadProject (args[1], project))
        return 1;
    bb::engine::SongRenderOptions o;
    o.what = getStringOption (args, "--what", "song");
    o.repeats = static_cast<int> (getOption (args, "--repeats", 1));
    o.tail = ! args.contains ("--no-tail");
    o.sampleRate = getOption (args, "--rate", 44100);
    o.seed = static_cast<unsigned> (getOption (args, "--seed", 1));
    o.bypassDynamics = args.contains ("--no-dynamics"); // diagnostics
    const int bits = static_cast<int> (getOption (args, "--bits", 24));
    int lastPercent = -1;
    o.onProgress = [&lastPercent] (double f)
    {
        const int p = static_cast<int> (f * 100);
        if (p / 10 != lastPercent / 10)
            std::cout << "  " << p << "%\n";
        lastPercent = p;
    };

    const auto start = juce::Time::getMillisecondCounterHiRes();
    const auto r = bb::engine::renderSong (project, o);
    const double took = (juce::Time::getMillisecondCounterHiRes() - start) / 1000;
    const double gain = bb::engine::exportGain (r.left, r.right);

    juce::AudioBuffer<float> buffer (2, static_cast<int> (r.left.size()));
    buffer.copyFrom (0, 0, r.left.data(), static_cast<int> (r.left.size()), static_cast<float> (gain));
    buffer.copyFrom (1, 0, r.right.data(), static_cast<int> (r.right.size()), static_cast<float> (gain));
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (args[2]);
    if (auto w = bb::io::writeWav (out, buffer, o.sampleRate, bits); w.failed())
    {
        std::cerr << w.getErrorMessage() << "\n";
        return 1;
    }
    if (args.contains ("--f32")) // raw float32 sides too, as the browser renders are saved
    {
        out.withFileExtension ("").getSiblingFile (out.getFileNameWithoutExtension() + "-L.f32").replaceWithData (r.left.data(), r.left.size() * sizeof (float));
        out.getSiblingFile (out.getFileNameWithoutExtension() + "-R.f32").replaceWithData (r.right.data(), r.right.size() * sizeof (float));
    }
    std::cout << "Wrote " << out.getFullPathName() << ": " << juce::String (r.seconds, 2) << " s, " << r.voicesPlayed << " notes, peak "
              << juce::String (20 * std::log10 (std::max (1e-9f, buffer.getMagnitude (0, buffer.getNumSamples()) / static_cast<float> (gain))), 2)
              << " dBFS, export gain " << juce::String (20 * std::log10 (gain), 2) << " dB, rendered in " << juce::String (took, 2) << " s ("
              << juce::String (r.seconds / took, 1) << "x real time)\n";
    return 0;
}

int runCompareSong (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        printUsage();
        return 2;
    }
    const auto reference = juce::JSON::parse (juce::File::getCurrentWorkingDirectory().getChildFile (args[1]));
    auto* refs = reference.getDynamicObject();
    juce::var project;
    if (refs == nullptr || ! loadProject (args[2], project))
        return 2;

    // the metrics hold <song>-L and <song>-R; render as many runs as the browser did
    int runs = 1;
    double rate = 44100;
    for (auto& p : refs->getProperties())
    {
        runs = std::max (runs, static_cast<int> (p.value["runs"]));
        rate = p.value["sampleRate"];
    }
    std::vector<bb::io::SoundMetrics> left, right;
    bb::engine::SongRenderResult last;
    for (int run = 1; run <= runs; ++run)
    {
        bb::engine::SongRenderOptions o;
        o.sampleRate = rate;
        o.seed = static_cast<unsigned> (getOption (args, "--seed", 1)) + static_cast<unsigned> (run - 1);
        last = bb::engine::renderSong (project, o);
        left.push_back (bb::io::analyse (last.left.data(), static_cast<int> (last.left.size()), rate));
        right.push_back (bb::io::analyse (last.right.data(), static_cast<int> (last.right.size()), rate));
        std::cout << "  native run " << run << " / " << runs << "\n";
    }
    int failed = 0;
    for (auto& p : refs->getProperties())
    {
        const auto name = p.name.toString();
        const auto native = bb::io::average (name.endsWith ("-L") ? left : right);
        const auto c = bb::io::compare (native, bb::io::SoundMetrics::fromVar (p.value));
        failed += c.ok ? 0 : 1;
        std::cout << name.paddedRight (' ', 12) << c.summary() << "\n";
    }
    if (const auto wav = getStringOption (args, "--wav", {}); wav.isNotEmpty())
    {
        juce::AudioBuffer<float> buffer (2, static_cast<int> (last.left.size()));
        buffer.copyFrom (0, 0, last.left.data(), static_cast<int> (last.left.size()));
        buffer.copyFrom (1, 0, last.right.data(), static_cast<int> (last.right.size()));
        bb::io::writeWav (juce::File::getCurrentWorkingDirectory().getChildFile (wav), buffer, rate, 24);
    }
    std::cout << (failed == 0 ? "The song matches.\n" : "The song differs.\n");
    return failed == 0 ? 0 : 1;
}

int runRenderSound (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        printUsage();
        return 2;
    }
    const double rate = getOption (args, "--rate", 44100);
    const auto samples = bb::engine::renderOne (args[1], renderOptions (args, rate));
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (args[2]);
    if (out.hasFileExtension ("f32")) // raw float32, like the browser renders
    {
        out.getParentDirectory().createDirectory();
        out.replaceWithData (samples.data(), samples.size() * sizeof (float));
        std::cout << "Wrote " << out.getFullPathName() << "\n";
        return 0;
    }
    juce::AudioBuffer<float> buffer (1, static_cast<int> (samples.size()));
    buffer.copyFrom (0, 0, samples.data(), static_cast<int> (samples.size()));
    if (auto r = bb::io::writeWav (out, buffer, rate, 24); r.failed())
    {
        std::cerr << r.getErrorMessage() << "\n";
        return 1;
    }
    std::cout << "Wrote " << out.getFullPathName() << "\n";
    return 0;
}

int runGoldenMetrics (const juce::StringArray& args)
{
    if (args.size() < 3)
    {
        printUsage();
        return 2;
    }
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (args[1]);
    const double rate = getOption (args, "--rate", 44100);
    auto* all = new juce::DynamicObject();
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.f32");
    files.sort();
    // <id>.f32, or <id>.<run>.f32 for several renders of one sound (averaged)
    std::map<juce::String, std::vector<bb::io::SoundMetrics>> runs;
    for (auto& f : files)
    {
        juce::MemoryBlock data;
        f.loadFileAsData (data);
        const auto* x = static_cast<const float*> (data.getData());
        const auto name = f.getFileNameWithoutExtension();
        const auto id = name.contains (".") ? name.upToLastOccurrenceOf (".", false, false) : name;
        runs[id].push_back (bb::io::analyse (x, static_cast<int> (data.getSize() / sizeof (float)), rate));
    }
    for (auto& [id, list] : runs)
        all->setProperty (id, bb::io::average (list).toVar());
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (args[2]);
    out.getParentDirectory().createDirectory();
    if (! out.replaceWithText (juce::JSON::toString (juce::var (all), true) + "\n"))
    {
        std::cerr << "Could not write " << out.getFullPathName() << "\n";
        return 1;
    }
    std::cout << "Measured " << files.size() << " renders into " << out.getFullPathName() << "\n";
    return files.isEmpty() ? 1 : 0;
}

int runCompareSounds (const juce::StringArray& args)
{
    if (args.size() < 2)
    {
        printUsage();
        return 2;
    }
    const auto metricsFile = juce::File::getCurrentWorkingDirectory().getChildFile (args[1]);
    const auto reference = juce::JSON::parse (metricsFile);
    auto* refs = reference.getDynamicObject();
    if (refs == nullptr)
    {
        std::cerr << "Could not read " << metricsFile.getFullPathName() << "\n";
        return 2;
    }
    const auto wavDir = getStringOption (args, "--wav-dir", {});
    int failed = 0;
    for (auto& p : refs->getProperties())
    {
        const auto ref = bb::io::SoundMetrics::fromVar (p.value);
        // as many native renders (seeds 1..runs) as the reference averaged
        std::vector<bb::io::SoundMetrics> list;
        std::vector<float> samples;
        for (int run = 1; run <= ref.runs; ++run)
        {
            auto o = renderOptions (args, ref.sampleRate);
            o.seed = static_cast<unsigned> (run);
            samples = bb::engine::renderOne (p.name.toString(), o);
            list.push_back (bb::io::analyse (samples.data(), static_cast<int> (samples.size()), ref.sampleRate));
        }
        const auto native = bb::io::average (list);
        const auto c = bb::io::compare (native, ref);
        failed += c.ok ? 0 : 1;
        std::cout << (juce::String (p.name.toString()) + " ").paddedRight (' ', 24) << c.summary() << "  (peak " << juce::String (native.peakDb, 1)
                  << " vs " << juce::String (ref.peakDb, 1) << " dB)\n";
        if (wavDir.isNotEmpty())
        {
            juce::AudioBuffer<float> buffer (1, static_cast<int> (samples.size()));
            buffer.copyFrom (0, 0, samples.data(), static_cast<int> (samples.size()));
            const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (wavDir);
            dir.createDirectory();
            bb::io::writeWav (dir.getChildFile (p.name.toString() + ".wav"), buffer, ref.sampleRate, 24);
        }
    }
    std::cout << (failed == 0 ? "All sounds match.\n" : juce::String (failed) + " sound(s) differ.\n");
    return failed == 0 ? 0 : 1;
}
} // namespace

// bb-cli analyze <audio file>: what a recording or an export looks like, to find what spoils it
static int runAnalyze (const juce::StringArray& args)
{
    if (args.size() < 2)
        return 2;
    bb::io::DecodedAudio d;
    if (const auto r = bb::io::decodeAudioFile (juce::File (args[1]), d); r.failed())
    {
        std::cerr << r.getErrorMessage() << "\n";
        return 1;
    }
    const auto& L = d.channels[0];
    const auto& R = d.channels.size() > 1 ? d.channels[1] : d.channels[0];
    const size_t n = L.size();
    const double sr = d.sampleRate;
    std::cout << "rate " << sr << ", channels " << d.channels.size() << ", " << d.seconds() << " s\n";
    // level, clipping, clicks (a big jump between two samples whose neighbours are calm)
    double peak = 0, sumL = 0, sumR = 0, sumLR = 0, sumM = 0, sumS = 0;
    size_t clipped = 0, clicks = 0, zeros = 0;
    for (size_t i = 0; i < n; ++i)
    {
        peak = std::max (peak, (double) std::max (std::abs (L[i]), std::abs (R[i])));
        clipped += std::abs (L[i]) > .98f || std::abs (R[i]) > .98f ? 1 : 0;
        sumL += L[i] * (double) L[i];
        sumR += R[i] * (double) R[i];
        sumLR += L[i] * (double) R[i];
        const double m = .5 * (L[i] + R[i]), sd = .5 * (L[i] - R[i]);
        sumM += m * m;
        sumS += sd * sd;
        if (i > 2 && i + 2 < n)
        {
            const double jump = std::abs (L[i] - L[i - 1]), calm = std::max (std::abs (L[i - 1] - L[i - 2]), std::abs (L[i + 2] - L[i + 1]));
            clicks += jump > .25 && jump > 6 * calm ? 1 : 0;
        }
        zeros += L[i] == 0 && R[i] == 0 ? 1 : 0;
    }
    auto db = [] (double p) { return 10 * std::log10 (std::max (1e-12, p)); };
    std::cout << "peak " << 20 * std::log10 (std::max (1e-9, peak)) << " dBFS, rms L " << db (sumL / n) << " R " << db (sumR / n) << " dB\n";
    std::cout << "clipped samples " << clipped << ", clicks " << clicks << ", exact-zero samples " << zeros << "\n";
    std::cout << "L/R correlation " << sumLR / std::sqrt (std::max (1e-12, sumL * sumR)) << ", side vs mid " << db (sumS / n) - db (sumM / n) << " dB\n";
    // loudness every 250 ms (mid), and sudden gaps inside loud parts
    std::cout << "rms every 0.25 s (dB):";
    const size_t w = (size_t) (sr / 4);
    std::vector<double> lv;
    for (size_t a = 0; a + w <= n; a += w)
    {
        double e = 0;
        for (size_t i = a; i < a + w; ++i)
        {
            const double m = .5 * (L[i] + R[i]);
            e += m * m;
        }
        lv.push_back (db (e / w));
    }
    for (auto v : lv)
        std::cout << " " << (int) std::round (v);
    std::cout << "\n";
    size_t gaps = 0;
    const size_t g = (size_t) (sr * .005);
    for (size_t a = g; a + 2 * g < n; a += g)
    {
        double e0 = 0, e1 = 0, e2 = 0;
        for (size_t i = 0; i < g; ++i)
        {
            e0 += L[a - g + i] * (double) L[a - g + i];
            e1 += L[a + i] * (double) L[a + i];
            e2 += L[a + g + i] * (double) L[a + g + i];
        }
        gaps += e1 < 1e-3 * std::min (e0, e2) && std::min (e0, e2) > g * 1e-4 ? 1 : 0;
    }
    std::cout << "5 ms dropouts inside sound: " << gaps << "\n";
    // the average spectrum (4096-point, Hann), in octave bands
    const int N = 4096;
    std::vector<double> acc (N / 2, 0.0);
    int frames = 0;
    for (size_t a = 0; a + N <= n; a += N / 2, ++frames)
    {
        std::vector<double> re (N), im (N, 0.0);
        for (int i = 0; i < N; ++i)
            re[(size_t) i] = .5 * (L[a + (size_t) i] + R[a + (size_t) i]) * (.5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * i / N));
        bb::dsp::vdsp::fft (re, im, false);
        for (int k = 0; k < N / 2; ++k)
            acc[(size_t) k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
    }
    std::cout << "octave bands (dB, relative):";
    for (double f = 31.25; f < sr / 2; f *= 2)
    {
        double e = 0;
        for (int k = (int) (f / sr * N); k < (int) (2 * f / sr * N) && k < N / 2; ++k)
            e += acc[(size_t) k];
        std::cout << " " << (int) f << "Hz:" << (int) std::round (db (e / std::max (1, frames)));
    }
    std::cout << "\n";
    // the pitch (YIN every 10 ms): how close the voiced frames sit to an exact semitone. Natural singing
    // and speech slide between notes; hard auto-tune parks most frames within a few cents of one.
    std::vector<float> mid (n);
    for (size_t i = 0; i < n; ++i)
        mid[i] = .5f * (L[i] + R[i]);
    const auto pt = bb::dsp::analyzePitch (mid, sr);
    int voiced = 0, near = 0, jumps = 0;
    double lastM = -1;
    for (size_t i = 0; i < pt.f0.size(); ++i)
    {
        if (pt.f0[i] <= 0)
        {
            lastM = -1;
            continue;
        }
        const double m = 69 + 12 * std::log2 (pt.f0[i] / 440.0);
        ++voiced;
        near += std::abs (m - std::round (m)) < .1 ? 1 : 0;
        if (lastM >= 0 && std::abs (m - lastM) >= .9 && std::abs (m - lastM) < 3)
            ++jumps; // a whole-semitone step from one 10 ms frame to the next
        lastM = m;
    }
    std::cout << "voiced frames " << voiced << " (" << voiced * 10 << " ms), within 10 cents of a semitone: "
              << (voiced > 0 ? 100 * near / voiced : 0) << "% (about 20% when untuned), sudden semitone steps: " << jumps << "\n";
    return 0;
}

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

    if (args[0] == "render")
        return runRender (args);

    if (args[0] == "compare-song")
        return runCompareSong (args);

    if (args[0] == "render-sound")
        return runRenderSound (args);

    if (args[0] == "golden-metrics")
        return runGoldenMetrics (args);

    if (args[0] == "compare-sounds")
        return runCompareSounds (args);

    if (args[0] == "analyze")
        return runAnalyze (args);

    std::cerr << "Unknown command: " << args[0] << "\n";
    printUsage();
    return 2;
}
