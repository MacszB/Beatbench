#include "io/AudioImport.h"

#include "platform/windows/MediaFoundationDecoder.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace bb::io
{
bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;mp3;m4a;mp4;aac;ogg;oga;opus;flac;webm;aif;aiff;caf;wma");
}

juce::String soundNameFor (const juce::File& f)
{
    auto n = f.getFileNameWithoutExtension().replaceCharacter ('_', ' ');
    while (n.contains ("  "))
        n = n.replace ("  ", " ");
    n = n.trim().substring (0, 60);
    return n.isEmpty() ? juce::String ("Sample") : n;
}

juce::Result decodeAudioFile (const juce::File& f, DecodedAudio& out, double maxSeconds)
{
    out = {};
    juce::AudioFormatManager fm;
    fm.registerFormat (new juce::WavAudioFormat(), true);
    fm.registerFormat (new juce::AiffAudioFormat(), false);
    fm.registerFormat (new juce::FlacAudioFormat(), false);
    fm.registerFormat (new juce::OggVorbisAudioFormat(), false);
    if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); r != nullptr)
    {
        if (maxSeconds > 0 && r->lengthInSamples > maxSeconds * r->sampleRate)
            return juce::Result::fail ("longer than the limit");
        const int n = static_cast<int> (r->lengthInSamples), chans = static_cast<int> (std::min (2u, r->numChannels));
        juce::AudioBuffer<float> b (chans, n);
        if (! r->read (&b, 0, n, 0, true, chans > 1))
            return juce::Result::fail ("could not be read");
        for (int c = 0; c < chans; ++c)
            out.channels.emplace_back (b.getReadPointer (c), b.getReadPointer (c) + n);
        out.sampleRate = r->sampleRate;
        return juce::Result::ok();
    }
#if JUCE_WINDOWS
    return platform::decodeWithMediaFoundation (f, out.channels, out.sampleRate, maxSeconds);
#else
    return juce::Result::fail ("unsupported format");
#endif
}
} // namespace bb::io
