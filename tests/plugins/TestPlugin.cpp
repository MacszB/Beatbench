// Test plug-ins for Phase 9 (built with the tests, never shipped). One source, three builds:
//   BB_TEST_KIND 1  "BB Test Synth":  an instrument, a sine per note (velocity, pitch bend +-2), a Level parameter
//   BB_TEST_KIND 2  "BB Test Gain":   an effect, a Gain parameter, delays its output 64 samples and reports it
//   BB_TEST_KIND 3  "BB Test Crash":  crashes when it is created (the scanner must survive it)
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>

namespace
{
class TestPlugin final : public juce::AudioProcessor
{
public:
    TestPlugin()
        : AudioProcessor (BB_TEST_KIND == 1 ? BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)
                                            : BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true))
    {
#if BB_TEST_KIND == 3
        volatile int* p = nullptr;
        *p = 1; // an access violation, as a broken plug-in would
#endif
        addParameter (amount = new juce::AudioParameterFloat (juce::ParameterID { BB_TEST_KIND == 1 ? "level" : "gain", 1 }, BB_TEST_KIND == 1 ? "Level" : "Gain", 0.0f, 2.0f, .5f));
        if (BB_TEST_KIND == 2)
            setLatencySamples (64);
    }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return BB_TEST_KIND == 1; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate;
        delay.assign (2, std::vector<float> (64, 0.0f));
        dpos = 0;
        for (auto& v : voices)
            v = {};
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        const int n = b.getNumSamples();
        const float a = amount->get();
#if BB_TEST_KIND == 1
        b.clear();
        int at = 0;
        const auto renderTo = [&] (int end)
        {
            for (int i = at; i < end; ++i)
            {
                float s = 0;
                for (auto& v : voices)
                    if (v.on)
                    {
                        s += static_cast<float> (std::sin (v.phase)) * v.vel * .3f;
                        v.phase += 2 * juce::MathConstants<double>::pi * 440 * std::pow (2.0, (v.note - 69 + bend) / 12) / sr;
                    }
                for (int c = 0; c < b.getNumChannels(); ++c)
                    b.setSample (c, i, s * a);
            }
            at = end;
        };
        for (const auto m : midi)
        {
            renderTo (std::min (n, m.samplePosition));
            const auto msg = m.getMessage();
            if (msg.isNoteOn())
            {
                for (auto& v : voices)
                    if (! v.on)
                    {
                        v = { true, msg.getNoteNumber(), msg.getFloatVelocity(), 0.0 };
                        break;
                    }
            }
            else if (msg.isNoteOff())
            {
                for (auto& v : voices)
                    if (v.on && v.note == msg.getNoteNumber())
                        v.on = false;
            }
            else if (msg.isPitchWheel())
                bend = (msg.getPitchWheelValue() - 8192) / 8192.0 * 2;
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                for (auto& v : voices)
                    v.on = false;
        }
        renderTo (n);
#else
        // gain, then a 64-sample delay (the latency it reports)
        for (int c = 0; c < std::min (2, b.getNumChannels()); ++c)
        {
            auto* x = b.getWritePointer (c);
            auto& d = delay[static_cast<size_t> (c)];
            int p = dpos;
            for (int i = 0; i < n; ++i)
            {
                const float y = d[static_cast<size_t> (p)];
                d[static_cast<size_t> (p)] = x[i] * a * 2;
                x[i] = y;
                p = (p + 1) % 64;
            }
        }
        dpos = (dpos + n) % 64;
        juce::ignoreUnused (midi);
#endif
    }

    void getStateInformation (juce::MemoryBlock& out) override
    {
        juce::MemoryOutputStream s (out, false);
        s.writeFloat (amount->get());
    }
    void setStateInformation (const void* data, int size) override
    {
        if (size >= 4)
            *amount = juce::MemoryInputStream (data, static_cast<size_t> (size), false).readFloat();
    }

private:
    juce::AudioParameterFloat* amount = nullptr;
    double sr = 48000, bend = 0;
    struct Voice
    {
        bool on = false;
        int note = 60;
        float vel = 0;
        double phase = 0;
    };
    Voice voices[16];
    std::vector<std::vector<float>> delay;
    int dpos = 0;
};
} // namespace

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestPlugin(); }
