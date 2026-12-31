#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <vector>

// Words performed to a song instead of read aloud: which sixteenth every syllable falls on, which note it gets and how
// long it is held. Plans only; vocals/AiVocal does it to the voice.
namespace bb::voice
{
// what the song is like (assistant::songFeel finds out)
struct Feel
{
    double swing = 0;               // 0 to 1, as in the project
    std::array<double, 12> notes {}; // how much the song uses C, C sharp, ...
    double energy = .5, melodic = .5; // 0 to 1: calm or hard; rapped or sung
    bool halfTime = false;          // the snare only on the third beat, as in trap
    bool heard = false;             // there is a song
    juce::String about;             // "140 BPM, F minor, half-time drums"
};

// what the model said, sound by sound
struct Spoken
{
    juce::String sounds;
    std::vector<double> lengths; // in seconds: before the first sound, each sound (stress marks and spaces too), after the last
};

struct Syllable
{
    double from = 0, vowel = 0, vowelEnd = 0, to = 0; // in the speech, in seconds; from: its first consonant, to: its last sound's end
    double stress = 0;                                // 0, .5 or 1
    bool wordEnd = false;
    bool hummed = false;                              // it begins with an m, n, l, r, w or y: there is a voice in it from the start
    double pause = 0;                                 // punctuation after it: .5 a comma, 1 a full stop
};
std::vector<Syllable> syllablesOf (const Spoken& s);

struct Performance
{
    struct Sung { double start = 0, vowel = 0, vowelEnd = 0, end = 0; int step = 0; double note = 60, gain = 1; bool last = false; }; // in the result, in seconds
    std::vector<Sung> sung;
    std::vector<std::pair<double, double>> walk; // from the result's time to the speech's
    std::vector<std::pair<double, double>> rests; // silent in the result
    double seconds = 0;
    int stepsInBeat = 4; // 3: triplets
    double bars (double bpm) const { return seconds * bpm / 240; }
};
// lead: how long before the first sixteenth's vowel the sound begins (as all of them do). usual: the voice's own middle
// note. tone: how far above it each syllable was spoken (in semitones). take: another number, another way to do it
Performance perform (const std::vector<Syllable>& s, const Feel& feel, double bpm, int key, bool minor, double usual, const std::vector<double>& tone, int take);
double stepTime (int step, int stepsInBeat, double bpm, double swing);
} // namespace bb::voice
