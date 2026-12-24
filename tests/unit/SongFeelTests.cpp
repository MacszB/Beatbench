// What the helper hears in a song: checked on songs made here, whose tempo, key and drums are known.
#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "assistant/SongFeel.h"
#include "engine/SongRender.h"
#include "io/AudioImport.h"
#include "platform/Loopback.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <iostream>

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

using namespace bb;

namespace
{
struct Made
{
    juce::String what;
    double bpm = 0;
    int key = 0;
    bool minor = true;
    std::vector<std::vector<float>> audio;
};
Made render (const juce::String& ask, int seed, double sampleRate = 44100, int repeats = 6)
{
    assistant::forgetTalk();
    model::ProjectState st;
    st.setProject (model::blank (16, 120));
    juce::Random rnd (seed * 7654321);
    const auto r = assistant::local (ask, st.project(), rnd);
    assistant::Hooks hooks;
    assistant::run (st, r.actions, hooks);
    engine::SongRenderOptions o;
    o.what = "pattern";
    o.repeats = repeats;
    o.sampleRate = sampleRate;
    auto a = engine::renderSong (st.project(), o);
    Made m { ask, js::toNumber (js::get (st.project(), "bpm")), static_cast<int> (js::toNumber (js::get (st.project(), "key"))), js::get (st.project(), "scale").toString() != "major", {} };
    m.audio = { std::move (a.left), std::move (a.right) };
    return m;
}
bool sameTempo (double a, double b, double within) // (or counted at half or double the speed)
{
    for (double t : { 1.0, 2.0, .5 })
        if (std::abs (a * t - b) <= within * b)
            return true;
    return false;
}
} // namespace

namespace
{
const std::vector<juce::String>& manyAsks()
{
    static const std::vector<juce::String> v = []
    {
        std::vector<juce::String> a;
        const juce::StringArray kinds { "house", "trap", "boom bap", "pop", "techno", "drum and bass", "synthwave", "rock", "reggaeton", "disco", "lofi", "r&b", "drill", "uk garage", "afrobeats", "funk", "dubstep", "trance", "jersey club", "amapiano" };
        const juce::StringArray keys { "A minor", "F minor", "D minor", "G major", "C minor", "E minor", "F# minor", "A major", "B minor", "D major", "Eb major", "G minor", "C# minor", "C major", "Bb minor", "E major", "G# minor", "F major", "D# minor", "B major" };
        for (int i = 0; i < 40; ++i)
            a.push_back ("make a " + kinds[i % 20] + " beat with chords, a bass line and a melody in " + keys[(i * 7 + i / 20 * 3) % 20]);
        return a;
    }();
    return v;
}
bool sameKey (const assistant::SongFeel& f, const Made& m) // (or the key with the same notes)
{
    return f.key >= 0 && ((f.key == m.key && f.minor == m.minor) || (f.minor != m.minor && (f.minor ? (f.key + 3) % 12 == m.key : (m.key + 3) % 12 == f.key)));
}
void show (const Made& m, const assistant::SongFeel& f)
{
    juce::String c;
    for (int d : f.chords)
        c << d << " ";
    std::cout << m.what.fromFirstOccurrenceOf ("a ", false, false).upToFirstOccurrenceOf (" beat", false, false) << ": " << m.bpm << " " << model::noteNames()[static_cast<size_t> (m.key)] << (m.minor ? "m" : "") << "; heard " << f.bpm << (f.sure ? "" : "?") << " "
              << (f.key >= 0 ? model::noteNames()[static_cast<size_t> (f.key)] : juce::String ("-")) << (f.minor ? "m" : "") << (f.keySure ? "" : "?") << " k " << f.kick << " s " << f.snare << " h " << f.hat << " sw " << f.swing << " ch " << c << "/ " << f.genre
              << " low " << f.low << " br " << f.bright << " bz " << f.busy << (sameTempo (f.bpm, m.bpm, .01) ? "" : "  TEMPO") << (sameKey (f, m) ? "" : "  KEY") << "\n";
}
} // namespace

// Tuning: BB_FEEL_DIR holds the made songs; BB_FEEL_PART = "k/n" makes a share of them.
TEST_CASE ("Songs to hear, made", "[.feelmake]")
{
    const juce::File dir (juce::SystemStats::getEnvironmentVariable ("BB_FEEL_DIR", {}));
    const auto part = juce::SystemStats::getEnvironmentVariable ("BB_FEEL_PART", "0/1");
    const int k = part.getIntValue(), n = part.fromFirstOccurrenceOf ("/", false, false).getIntValue();
    REQUIRE (dir.isDirectory());
    for (int i = k; i < static_cast<int> (manyAsks().size()); i += n)
    {
        const auto m = render (manyAsks()[static_cast<size_t> (i)], i + 1, 24000, 5);
        juce::FileOutputStream o (dir.getChildFile (juce::String (i).paddedLeft ('0', 2) + ".raw"));
        o.setPosition (0);
        o.truncate();
        o.writeDouble (m.bpm);
        o.writeInt (m.key);
        o.writeInt (m.minor ? 1 : 0);
        o.writeInt (static_cast<int> (m.audio[0].size()));
        for (size_t c = 0; c < 2; ++c)
            o.write (m.audio[c].data(), m.audio[c].size() * sizeof (float));
    }
}
TEST_CASE ("Songs heard", "[.feelhear]")
{
    const juce::File dir (juce::SystemStats::getEnvironmentVariable ("BB_FEEL_DIR", {}));
    int tempo = 0, key = 0, all = 0;
    for (int i = 0; i < static_cast<int> (manyAsks().size()); ++i)
    {
        juce::FileInputStream in (dir.getChildFile (juce::String (i).paddedLeft ('0', 2) + ".raw"));
        if (! in.openedOk())
            continue;
        Made m { manyAsks()[static_cast<size_t> (i)], in.readDouble(), in.readInt(), in.readInt() != 0, {} };
        const auto n = static_cast<size_t> (in.readInt());
        for (int c = 0; c < 2; ++c)
        {
            m.audio.emplace_back (n);
            in.read (m.audio.back().data(), static_cast<int> (n * sizeof (float)));
        }
        const auto f = assistant::songFeel (m.audio, 24000);
        ++all;
        tempo += sameTempo (f.bpm, m.bpm, .01) ? 1 : 0;
        key += sameKey (f, m) ? 1 : 0;
        show (m, f);
    }
    std::cout << "TEMPO " << tempo << " KEY " << key << " of " << all << "\n";
}

// Real recordings: BB_FEEL_LIST = a file of "path TAB bpm TAB what it is".
TEST_CASE ("Recordings heard", "[.feelfiles]")
{
    juce::StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_FEEL_LIST", {})).readLines (lines);
    int right = 0, all = 0;
    for (auto& l : lines)
    {
        const auto w = juce::StringArray::fromTokens (l, "\t", "");
        io::DecodedAudio a;
        if (w.size() < 3 || io::decodeAudioFile (juce::File (w[0]), a).failed())
            continue;
        // BB_FEEL_CUT: only that many seconds from the middle, as when it listens
        if (const double cut = juce::SystemStats::getEnvironmentVariable ("BB_FEEL_CUT", {}).getDoubleValue(); cut > 0)
            for (auto& c : a.channels)
            {
                const auto n = std::min (c.size(), static_cast<size_t> (cut * a.sampleRate)), from = (c.size() - n) / 2;
                c = std::vector<float> (c.begin() + static_cast<std::ptrdiff_t> (from), c.begin() + static_cast<std::ptrdiff_t> (from + n));
            }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto f = assistant::songFeel (a.channels, a.sampleRate, w[2]);
        const bool ok = sameTempo (f.bpm, w[1].getDoubleValue(), .02);
        ++all;
        right += ok ? 1 : 0;
        std::cout << "published " << w[1] << " (" << w[2] << (ok ? ")" : ")  TEMPO") << ", took " << static_cast<int> (juce::Time::getMillisecondCounterHiRes() - t0) << " ms for " << static_cast<int> (f.seconds) << " s\n" << f.about() << "\n k " << f.kick << " s " << f.snare << " h " << f.hat << "\n\n";
    }
    std::cout << "TEMPO " << right << " of " << all << "\n";
}

TEST_CASE ("A song's tempo, key and drums are heard", "[assistant][feel]")
{
    int tempo = 0, key = 0;
    for (int i : { 1, 3, 6 })
    {
        const auto m = render (manyAsks()[static_cast<size_t> (i)], i + 1, 24000, 5);
        const auto f = assistant::songFeel (m.audio, 24000, "Test song");
        INFO (m.what << ": " << f.about());
        tempo += sameTempo (f.bpm, m.bpm, .01) ? 1 : 0;
        key += sameKey (f, m) ? 1 : 0;
        CHECK (f.kick.length() == 16);
        CHECK_FALSE (f.chords.empty());
        CHECK (f.about().contains ("Test song"));
        CHECK (f.style().genre.isNotEmpty());
    }
    CHECK (tempo == 3);
    CHECK (key >= 2);
    // silence, and too little to go by
    CHECK_FALSE (assistant::songFeel ({ std::vector<float> (24000 * 8, 0.0f) }, 24000).valid());
    CHECK_FALSE (assistant::songFeel ({ std::vector<float> (2000, .3f) }, 24000).valid());
}

TEST_CASE ("The helper makes something with the feel of a song it heard", "[assistant][feel]")
{
    assistant::forgetTalk();
    model::ProjectState st;
    st.setProject (model::blank (16, 120));
    juce::Random rnd (7654321);
    const auto find = [] (const assistant::LocalReply& r, const char* what)
    {
        for (auto& a : r.actions)
            if (js::get (a, "do").toString() == what)
                return a;
        return juce::var();
    };
    assistant::SongFeel f;
    f.name = "Some Band - Night Drive";
    f.bpm = 103;
    f.sure = f.keySure = true;
    f.key = 6;
    f.minor = true;
    f.chords = { 0, 5, 2, 6 };
    f.kick = "x-----x-x-------";
    f.snare = "----x-------x---";
    f.hat = "x-x-x-x-x-x-x-x-";
    f.genre = "synthwave";
    // nothing heard yet: "like it" means nothing special
    CHECK (js::toNumber (js::get (find (assistant::local ("make a beat like that song", st.project(), rnd), "tempo"), "bpm")) != 103);
    assistant::forgetTalk();
    const auto said = assistant::heard (f);
    CHECK (said.contains ("103 BPM"));
    CHECK (said.contains ("F# minor"));
    for (auto* q : { "yes", "make a beat like it", "make a beat like that song", "make something like the song i sent you", "make a beat like Some Band - Night Drive", "create something in the style of that track" })
    {
        assistant::forgetTalk();
        assistant::heard (f);
        const auto r = assistant::local (q, st.project(), rnd);
        INFO (q << ": " << r.say);
        CHECK (js::toNumber (js::get (find (r, "tempo"), "bpm")) == 103);
        bool kick = false;
        for (auto& a : r.actions)
            kick = kick || js::get (a, "steps").toString().startsWith (f.kick);
        CHECK (kick);
    }
    // what's there gets that feel
    {
        assistant::Hooks hooks;
        assistant::run (st, assistant::local ("make a trap beat", st.project(), rnd).actions, hooks);
        assistant::heard (f);
        const auto r = assistant::local ("make my beat sound like it", st.project(), rnd);
        INFO (r.say);
        CHECK (js::toNumber (js::get (find (r, "tempo"), "bpm")) == 103);
        CHECK (js::isNullish (find (r, "newPattern")));
    }
    // liking it isn't asking for it
    CHECK (assistant::local ("i like it", st.project(), rnd).actions.isEmpty());
    assistant::forgetTalk();
    // asking it to listen
    const auto hear = [&] (const char* q) { return js::get (find (assistant::local (q, st.project(), rnd), "hear"), "what").toString(); };
    CHECK (hear ("listen to a song") == "listen");
    CHECK (hear ("can you learn from a song") == "file"); // (not the tutorial)
    CHECK (juce::String (assistant::local ("is it possible to learn from a song", st.project(), rnd).say).startsWith ("Yes."));
    CHECK (hear ("can you listen to the song in my browser") == "listen");
    CHECK (hear ("analyze this mp3") == "file");
    CHECK (hear ("stop listening") == "stop");
    CHECK (hear ("make a trap song").isEmpty());
    CHECK (assistant::local ("https://www.youtube.com/watch?v=abc make a beat like this", st.project(), rnd).actions.isEmpty());
    CHECK (assistant::local ("https://youtu.be/abc", st.project(), rnd).say.contains ("Listen"));
    CHECK (assistant::songName ("01 - Some Band - Night_Drive (Official Video) [HD]") == "Some Band - Night Drive");
}

// The PC's sound, for real: a tone too high and quiet to notice is played by this program (left out) or by another one.
// Run by hand: BB_TONE_FOR = seconds makes this the other one.
TEST_CASE ("The PC's sound is heard, without ours", "[.loopback]")
{
    // a second of it as a WAV, looped by Windows
    juce::MemoryOutputStream wav;
    constexpr int rate = 48000;
    wav << "RIFF";
    wav.writeInt (36 + rate * 4);
    wav << "WAVEfmt ";
    wav.writeInt (16);
    wav.writeShort (1);
    wav.writeShort (2);
    wav.writeInt (rate);
    wav.writeInt (rate * 4);
    wav.writeShort (4);
    wav.writeShort (16);
    wav << "data";
    wav.writeInt (rate * 4);
    for (int i = 0; i < rate; ++i)
        for (int c = 0; c < 2; ++c)
            wav.writeShort (static_cast<short> (std::lround (100 * std::sin (2 * 3.14159265358979 * 17000 * i / rate))));
    const auto play = [&wav] (bool on) { PlaySoundW (on ? static_cast<LPCWSTR> (wav.getData()) : nullptr, nullptr, on ? SND_MEMORY | SND_ASYNC | SND_LOOP | SND_NODEFAULT : 0); };
    if (const int secs = juce::SystemStats::getEnvironmentVariable ("BB_TONE_FOR", {}).getIntValue(); secs > 0)
    {
        play (true);
        juce::Thread::sleep (secs * 1000);
        play (false);
        return;
    }
    const auto level = [] (const platform::Heard& h)
    {
        double re = 0, im = 0;
        const auto& x = h.channels[0];
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double w = 2 * 3.14159265358979 * 17000 * static_cast<double> (i) / h.sampleRate;
            re += x[i] * std::cos (w);
            im += x[i] * std::sin (w);
        }
        return x.empty() ? 0.0 : 2 * std::sqrt (re * re + im * im) / static_cast<double> (x.size());
    };
    std::atomic<bool> stop { false };
    const bool own = juce::SystemStats::getEnvironmentVariable ("BB_TONE_OWN", {}).isNotEmpty();
    if (own)
        play (true);
    const auto h = platform::hearPc (2, 2.5, stop, {});
    play (false);
    std::cout << (own ? "own tone: " : "other's tone: ") << "error '" << h.error << "', without us " << h.withoutUs << ", samples " << h.channels[0].size() << ", tone " << level (h) << "\n";
}
