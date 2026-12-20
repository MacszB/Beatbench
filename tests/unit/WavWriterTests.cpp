#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "io/WavWriter.h"

TEST_CASE ("writeWav round-trips a 24-bit stereo buffer", "[io][wav]")
{
    constexpr int numSamples = 4800;
    juce::AudioBuffer<float> buffer (2, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        buffer.setSample (0, i, 0.5f * std::sin (0.01f * static_cast<float> (i)));
        buffer.setSample (1, i, -0.25f);
    }

    juce::TemporaryFile temp (".wav");
    REQUIRE (bb::io::writeWav (temp.getFile(), buffer, 48000.0, 24).wasOk());

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (temp.getFile()));
    REQUIRE (reader != nullptr);
    CHECK (reader->sampleRate == 48000.0);
    CHECK (reader->numChannels == 2);
    CHECK (reader->bitsPerSample == 24);
    REQUIRE (reader->lengthInSamples == numSamples);

    juce::AudioBuffer<float> back (2, numSamples);
    reader->read (&back, 0, numSamples, 0, true, true);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < numSamples; ++i)
            REQUIRE (back.getSample (ch, i) == Catch::Approx (buffer.getSample (ch, i)).margin (1.0 / 8388608.0 * 2));
}

TEST_CASE ("writeWav rejects unsupported bit depths", "[io][wav]")
{
    juce::AudioBuffer<float> buffer (1, 16);
    buffer.clear();
    juce::TemporaryFile temp (".wav");
    CHECK (bb::io::writeWav (temp.getFile(), buffer, 48000.0, 12).failed());
}
