#include "io/Mp3Writer.h"

#include <lame.h>

#include <vector>

namespace bb::io
{
namespace
{
struct Lame
{
    juce::DynamicLibrary dll;
    decltype (&lame_init) init = nullptr;
    decltype (&lame_set_in_samplerate) setInRate = nullptr;
    decltype (&lame_set_out_samplerate) setOutRate = nullptr;
    decltype (&lame_set_num_channels) setChannels = nullptr;
    decltype (&lame_set_brate) setBitrate = nullptr;
    decltype (&lame_set_mode) setMode = nullptr;
    decltype (&lame_set_quality) setQuality = nullptr;
    decltype (&lame_set_VBR) setVbr = nullptr;
    decltype (&lame_init_params) initParams = nullptr;
    decltype (&lame_encode_buffer_ieee_float) encode = nullptr;
    decltype (&lame_encode_flush) flush = nullptr;
    decltype (&lame_get_lametag_frame) tagFrame = nullptr;
    decltype (&lame_close) close = nullptr;
    decltype (&get_lame_version) version = nullptr;
    bool ok = false;

    Lame()
    {
        const auto path = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("libmp3lame.dll");
        if (! dll.open (path.getFullPathName()))
            return;
        const auto get = [this] (auto& fn, const char* name) { fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> (dll.getFunction (name)); return fn != nullptr; };
        ok = get (init, "lame_init") && get (setInRate, "lame_set_in_samplerate") && get (setOutRate, "lame_set_out_samplerate")
          && get (setChannels, "lame_set_num_channels") && get (setBitrate, "lame_set_brate") && get (setMode, "lame_set_mode")
          && get (setQuality, "lame_set_quality") && get (setVbr, "lame_set_VBR") && get (initParams, "lame_init_params")
          && get (encode, "lame_encode_buffer_ieee_float") && get (flush, "lame_encode_flush") && get (tagFrame, "lame_get_lametag_frame")
          && get (close, "lame_close") && get (version, "get_lame_version");
    }
};

Lame& lame()
{
    static Lame l;
    return l;
}
} // namespace

juce::String lameVersion() { return lame().ok ? juce::String (lame().version()) : juce::String(); }

juce::Result writeMp3 (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate, int kbps)
{
    auto& l = lame();
    if (! l.ok)
        return juce::Result::fail ("MP3 export needs libmp3lame.dll beside Beatbench.exe");
    auto* gf = l.init();
    if (gf == nullptr)
        return juce::Result::fail ("LAME could not start");
    const int rate = juce::roundToInt (sampleRate);
    l.setInRate (gf, rate);
    l.setOutRate (gf, rate);
    l.setChannels (gf, 2);
    l.setMode (gf, JOINT_STEREO);
    l.setVbr (gf, vbr_off);
    l.setBitrate (gf, kbps);
    l.setQuality (gf, 2); // high quality, still fast
    if (l.initParams (gf) < 0)
    {
        l.close (gf);
        return juce::Result::fail ("LAME does not support " + juce::String (kbps) + " kbps at " + juce::String (rate) + " Hz");
    }
    file.deleteFile();
    juce::FileOutputStream out (file);
    if (! out.openedOk())
    {
        l.close (gf);
        return juce::Result::fail ("Could not write " + file.getFullPathName());
    }
    const int n = buffer.getNumSamples();
    const float* left = buffer.getReadPointer (0);
    const float* right = buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0);
    constexpr int chunk = 8192;
    std::vector<unsigned char> mp3 (static_cast<size_t> (chunk * 5 / 4 + 7200));
    for (int i = 0; i < n; i += chunk)
    {
        const int count = std::min (chunk, n - i);
        const int bytes = l.encode (gf, left + i, right + i, count, mp3.data(), static_cast<int> (mp3.size()));
        if (bytes < 0)
        {
            l.close (gf);
            return juce::Result::fail ("LAME encoding failed (" + juce::String (bytes) + ")");
        }
        out.write (mp3.data(), static_cast<size_t> (bytes));
    }
    const int tail = l.flush (gf, mp3.data(), static_cast<int> (mp3.size()));
    if (tail > 0)
        out.write (mp3.data(), static_cast<size_t> (tail));
    // the info tag replaces the empty first frame LAME reserved for it
    const auto tagSize = l.tagFrame (gf, mp3.data(), mp3.size());
    if (tagSize > 0 && tagSize <= mp3.size() && out.setPosition (0))
        out.write (mp3.data(), tagSize);
    out.flush();
    l.close (gf);
    return out.getStatus();
}
} // namespace bb::io
