#include "io/WavWriter.h"

namespace bb::io
{
juce::Result writeWav (const juce::File& file,
                       const juce::AudioBuffer<float>& buffer,
                       double sampleRate,
                       int bitsPerSample)
{
    if (bitsPerSample != 16 && bitsPerSample != 24 && bitsPerSample != 32)
        return juce::Result::fail ("Unsupported bit depth: " + juce::String (bitsPerSample));

    if (auto parent = file.getParentDirectory(); ! parent.exists())
        if (auto r = parent.createDirectory(); r.failed())
            return r;

    juce::TemporaryFile temp (file);
    {
        auto fileStream = std::make_unique<juce::FileOutputStream> (temp.getFile());
        if (! fileStream->openedOk())
            return juce::Result::fail ("Can't write " + temp.getFile().getFullPathName());

        std::unique_ptr<juce::OutputStream> stream = std::move (fileStream);

        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream,
                                           juce::AudioFormatWriterOptions {}
                                               .withSampleRate (sampleRate)
                                               .withNumChannels (buffer.getNumChannels())
                                               .withBitsPerSample (bitsPerSample));
        if (writer == nullptr)
            return juce::Result::fail ("The WAV writer could not be created");

        if (! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
            return juce::Result::fail ("Writing samples failed");
    }

    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Can't replace " + file.getFullPathName());

    return juce::Result::ok();
}
} // namespace bb::io
