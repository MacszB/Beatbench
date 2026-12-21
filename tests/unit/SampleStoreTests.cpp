#include "io/AudioImport.h"
#include "io/WavWriter.h"
#include "platform/windows/MediaFoundationDecoder.h"
#include "sampler/SampleStore.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace bb;

namespace
{
struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("bb-samples-test", "");
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

std::vector<float> sine (int n, double f, double sr, float amp = .5f)
{
    std::vector<float> x (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t> (i)] = amp * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * f * i / sr));
    return x;
}
} // namespace

TEST_CASE ("sample ids are the web app's (hashPCM)", "[samples]")
{
    // reference values from samples.js hashPCM run in Node
    const std::vector<int16_t> a { 0, 1, -1, 32767, -32768, 1234, -4321 };
    std::vector<int16_t> neg;
    for (auto v : a)
        neg.push_back (static_cast<int16_t> (-v)); // Int16Array wraps -(-32768) to -32768
    std::vector<int16_t> b (1000);
    for (size_t i = 0; i < b.size(); ++i)
        b[i] = static_cast<int16_t> (std::floor (std::sin (static_cast<double> (i) * .05) * 20000 + .5));
    CHECK (sampler::SampleStore::hashPCM ({ a }, 44100) == "smsusbbr1nmbrhj");
    CHECK (sampler::SampleStore::hashPCM ({ a, neg }, 48000) == "smv95kw1a0n0kd");
    CHECK (sampler::SampleStore::hashPCM ({ b }, 22050) == "sm7lw3aur36u06");
}

TEST_CASE ("a stored sample comes back exactly, from memory and from disk", "[samples]")
{
    TempDir t;
    const auto l = sine (4000, 440, 44100), r = sine (4000, 660, 44100, .3f);
    juce::String sid;
    {
        sampler::SampleStore store (t.dir);
        sid = store.store ({ l, r }, 44100, "Two tones");
        auto s = store.find (sid);
        REQUIRE (s != nullptr);
        CHECK (s->channels.size() == 2);
        CHECK (s->length == 4000);
        CHECK (s->name == "Two tones");
        // the same audio again: the same id
        CHECK (store.store ({ l, r }, 44100, "Again") == sid);
    }
    sampler::SampleStore again (t.dir);
    auto s = again.find (sid);
    REQUIRE (s != nullptr);
    CHECK (s->name == "Two tones");
    CHECK (s->sampleRate == 44100);
    const auto ints = sampler::SampleStore::toInt16 (l);
    bool exact = true;
    for (size_t i = 0; i < ints.size(); ++i)
        exact = exact && s->channels[0]->channels[0][i] == ints[i] / 32768.0f;
    CHECK (exact);
    auto rev = again.find (sid, true);
    REQUIRE (rev != nullptr);
    CHECK (rev->channels[1]->channels[0][0] == s->channels[1]->channels[0][3999]);
    CHECK (again.find ("smnothere") == nullptr);
}

TEST_CASE ("two identical sides are kept as one channel", "[samples]")
{
    TempDir t;
    sampler::SampleStore store (t.dir);
    const auto x = sine (1000, 100, 48000);
    auto s = store.find (store.store ({ x, x }, 48000, "Mono"));
    REQUIRE (s != nullptr);
    CHECK (s->channels.size() == 1);
}

TEST_CASE ("samples move between stores as the web app packs them", "[samples]")
{
    TempDir a, b;
    sampler::SampleStore from (a.dir), to (b.dir);
    const auto sid = from.store ({ sine (3000, 220, 44100) }, 44100, "Hum");
    const auto packed = from.pack ({ sid, sid });
    REQUIRE (packed.size() == 1);
    CHECK (packed[0]["ch"][0].toString().length() == (3000 * 2 + 2) / 3 * 4); // standard base64 of 6000 bytes
    CHECK (to.unpack (packed) == 1);
    auto s = to.find (sid);
    REQUIRE (s != nullptr);
    CHECK (s->name == "Hum");
    // and the unpacked audio hashes to the same id
    std::vector<int16_t> ints;
    for (auto v : s->channels[0]->channels[0])
        ints.push_back (static_cast<int16_t> (std::lround (v * 32768.0f)));
    CHECK (sampler::SampleStore::hashPCM ({ ints }, 44100) == sid);
}

TEST_CASE ("audio files are read through JUCE and through Media Foundation", "[samples]")
{
    TempDir t;
    const auto f = t.dir.getChildFile ("tone_file__name.wav");
    juce::AudioBuffer<float> buf (2, 4800);
    const auto x = sine (4800, 440, 48000);
    buf.copyFrom (0, 0, x.data(), 4800);
    buf.copyFrom (1, 0, x.data(), 4800, .5f);
    REQUIRE (io::writeWav (f, buf, 48000, 24).wasOk());
    CHECK (io::isAudioFile (f));
    CHECK (! io::isAudioFile (t.dir.getChildFile ("song.mid")));
    CHECK (io::soundNameFor (f) == "tone file name");

    io::DecodedAudio d;
    REQUIRE (io::decodeAudioFile (f, d).wasOk());
    CHECK (d.sampleRate == 48000);
    REQUIRE (d.channels.size() == 2);
    CHECK (d.channels[0].size() == 4800);
    CHECK (std::abs (d.channels[1][100] - .5f * x[100]) < 1e-4f);
    CHECK (io::decodeAudioFile (f, d, .05).failed()); // longer than 50 ms

    std::vector<std::vector<float>> chs;
    double sr = 0;
    REQUIRE (platform::decodeWithMediaFoundation (f, chs, sr, 0).wasOk());
    CHECK (sr == 48000);
    REQUIRE (chs.size() == 2);
    CHECK (chs[0].size() >= 4800);
    CHECK (std::abs (chs[0][1000] - x[1000]) < 1e-3f);
}

#include "io/Mp3Writer.h"

TEST_CASE ("an MP3 made with LAME is read back through Media Foundation", "[samples]")
{
    if (io::lameVersion().isEmpty())
        SKIP ("libmp3lame.dll is not beside the test program");
    TempDir t;
    const auto f = t.dir.getChildFile ("tone.mp3");
    juce::AudioBuffer<float> buf (2, 44100);
    const auto x = sine (44100, 440, 44100);
    buf.copyFrom (0, 0, x.data(), 44100);
    buf.copyFrom (1, 0, x.data(), 44100);
    REQUIRE (io::writeMp3 (f, buf, 44100, 192).wasOk());
    io::DecodedAudio d;
    REQUIRE (io::decodeAudioFile (f, d).wasOk());
    CHECK (d.sampleRate == 44100);
    CHECK (d.channels.size() == 2);
    // a second, plus the encoder's padding
    CHECK (d.seconds() > .99);
    CHECK (d.seconds() < 1.1);
    float peak = 0;
    for (auto v : d.channels[0])
        peak = std::max (peak, std::abs (v));
    CHECK (std::abs (peak - .5f) < .03f);
}
