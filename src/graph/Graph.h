#pragma once

#include "graph/Formula.h"

#include <functional>
#include <optional>

// The musical graph: every line is one equation and one sound. x is time in beats, the height is the pitch in semitones over
// the song's key note, and a gap in the curve is silence. A second equation may say how loud it is.
namespace bb::graph
{
enum class Sound { sine, triangle, square, saw, organ, bell, cowbell, noise, wave };
struct SoundInfo { const char* id; const char* name; const char* about; };
const std::vector<SoundInfo>& sounds();

struct Line
{
    juce::String name, y, loud; // the equations; loud empty: always full
    Sound sound = Sound::sine;
    double volume = .6, grit = 0;
    bool inKey = false, on = true;
};
struct Sheet
{
    juce::String title;
    int bars = 2;       // 1, 2 or 4: how long it is before it starts over
    double madeFor = 0; // the tempo it was written for; 0: any
    std::array<double, 4> sliders { 1, 1, 1, 1 };
    std::vector<Line> lines;

    double beats() const { return bars * 4.0; }
    void removeLine (int i); // the ones that use it keep their curve: its equation takes its place
    juce::var toVar() const;
    static Sheet from (const juce::var& v); // (anything unreadable is left out)
};
constexpr size_t mostLines = 12;

// what it is played to
struct Tune
{
    double bpm = 120;
    int key = 9; // 0 = C
    std::array<bool, 12> scale { true, false, true, true, false, true, false, true, true, false, true, false }; // from the key note
    int root() const { return 45 + ((key - 9) % 12 + 12) % 12; } // the note at height 0: A2 (110 Hz) up to G#3
    bool operator== (const Tune&) const = default;
};

// a sheet that has been read
class Score
{
public:
    Score (const Sheet& s, const Tune& t);
    const Sheet& sheet() const noexcept { return mine; }
    const Tune& tune() const noexcept { return song; }
    juce::String problem (int line) const; // what is wrong with it, in plain words
    // where its curve is drawn but its loudness is 0, for a beat or more: from and to, in beats
    std::optional<std::pair<double, double>> silentPart (int line) const;
    bool usesSlider (int i) const;
    // heights (as heard: in key if the line is) and loudness (0 to 1) at these beats; NaN: silent
    void at (int line, const double* x, int n, double* y, double* loud) const;
    // the whole loop as sound. stop (asked now and then): give up and return nothing
    std::vector<float> render (int line, double sampleRate, const std::function<bool()>& stop = {}) const;
    // a line's sound with another curve: heights and loudness for these beats. waves: so many of them in two seconds, to go round
    // without a seam (0: as it comes)
    using Curve = std::function<void (const double* beats, int n, double* y, double* loud)>;
    std::vector<float> synth (int line, size_t samples, double sampleRate, double waves, const Curve& curve, const std::function<bool()>& stop = {}) const;
    // what makes a difference to its sound, so that it's only made again when it has to be
    juce::String signature (int line) const;
    struct Note { int pitch = 60; double start = 0, length = 1, velocity = .8; }; // in steps (4 to a beat)
    std::vector<Note> notes (int line) const;

private:
    Sheet mine;
    Tune song;
    std::vector<Formula> y, loud;
    std::vector<std::vector<int>> needs; // the lines each one builds on, first to last
};
// lines on top of each other, kept from clipping
std::vector<float> mix (const std::vector<std::pair<const std::vector<float>*, double>>& parts);

const std::vector<Sheet>& examples(); // whole beats
bool outgrown (const Sheet& s); // it has an example's name, but it isn't that one any more
const std::vector<Line>& starters();  // single lines to add
} // namespace bb::graph
