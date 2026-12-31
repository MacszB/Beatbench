#pragma once

#include "vocals/Perform.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// AI vocals: a typed word or sentence, spoken or sung by a voice that doesn't exist. The voices are Kokoro-82M, an open
// model (Apache-2.0), run on this computer; they are downloaded once, when asked for. Singing, whispering and the like are
// made from the spoken words with the WORLD vocoder, as the built-in vocal chops were (tools/make-vocals.py).
namespace bb::voice
{
struct Singer
{
    const char* id;     // "nova"
    const char* name;
    const char* about;  // "a cool woman's voice"
    const char* file;   // of the model: "af_nova"
    const char* sha256;
    int note;           // where it sings comfortably (MIDI)
    bool man() const { return file[1] == 'm'; }
};
const std::vector<Singer>& singers();
int singerFor (const juce::String& words); // "a deep man", "whispering girl", "Nova"; -1: none is meant

enum class Way { spoken, note, tune, song }; // as said; held on one note; auto-tuned to the key; performed to the song's beat and notes
enum class Effect { none, whisper, robot, demon, tiny, phone, stutter, wide, harmony };
struct Named { const char* id; const char* name; const char* about; };
extern const char* const sampleWords; // what the previews say
const std::vector<Named>& ways();
const std::vector<Named>& effects();
Effect effectFor (const juce::String& words); // "a robot voice", "like a phone call"; none when none is meant

struct Ask
{
    juce::String text;
    juce::String language; // of languages(); empty: found out from the text
    int singer = 0;
    Way way = Way::spoken;
    Effect effect = Effect::none;
    double speed = 1;     // .5 to 2
    int note = 60;        // one note: which
    double seconds = 1.2; // one note: how long at least
    double pitch = 0;     // semitones higher or lower
    int key = 9;          // the tune's and the harmony's: 0 is C
    bool minor = true;
    double bpm = 120;     // the stutter's, and the song's
    Feel feel;            // the song, for Way::song
    int take = 0;         // the same words another way (Way::song)
};
struct Made
{
    juce::String problem;                     // empty: it worked
    std::vector<std::vector<float>> channels; // one, or two (wide)
    double sampleRate = 44100;
    std::optional<int> root;                  // the note it is on
    juce::StringArray guessed;                // words it had to guess
    juce::String language;                    // what the words were read as: "en"
    juce::String name;                        // what to call it
    Performance plan;                         // what falls where (Way::song)
    Ask ask;
};

// what happens to the model's speech (24 kHz), for the tests too
Made shape (std::vector<double> speech, const Ask& ask, const Spoken& spoken = {});

class Voices
{
public:
    explicit Voices (juce::File folder);
    ~Voices();
    void useFolder (const juce::File& f); // for the tests, before anything else
    static juce::int64 downloadBytes();
    bool installed() const;
    juce::Result install (const std::atomic<bool>& stop, const std::function<void (double, const juce::String&)>& progress);
    juce::Result remove();
    Made make (const Ask& ask); // waits: not on the message thread
    void sleep();               // frees its memory
    bool awake() const { return isAwake; }

private:
    class Model;
    juce::File folder;
    std::unique_ptr<Model> model;
    struct Speech { juce::String key; std::vector<double> sound, lengths; };
    std::vector<Speech> spoken; // the last ones, so another effect or pitch doesn't wait for the model
    std::mutex lock;
    std::atomic<bool> isAwake { false };
};

// The app's one set of voices (juce::SharedResourcePointer): downloads and works in the background.
class VoicesHome final : private juce::Timer
{
public:
    VoicesHome();
    ~VoicesHome() override;
    Voices voices;

    void download();
    void stopDownload() { halt = true; }
    bool downloading() const { return loading; }
    double progress() const { return done; }
    juce::String doing() const;
    juce::String problem() const;
    // makes one after the other; made is called on the message thread
    void make (const Ask& ask, std::function<void (const Made&)> made);
    // the same, but only the last one asked for: one still waiting is forgotten, and is never told
    void preview (const Ask& ask, std::function<void (const Made&)> made);
    bool busy() const { return waiting > 0; }

private:
    void timerCallback() override;
    void work(); // (message thread)
    std::thread loader, worker;
    std::atomic<bool> loading { false }, halt { false };
    std::atomic<double> done { 0 };
    std::atomic<int> waiting { 0 };
    std::atomic<juce::uint32> used { 0 };
    mutable std::mutex lock;
    std::condition_variable wake;
    std::vector<std::pair<Ask, std::function<void (const Made&)>>> queue;
    std::optional<std::pair<Ask, std::function<void (const Made&)>>> newest;
    bool quitting = false;
    juce::String what, wrong;
};
} // namespace bb::voice
