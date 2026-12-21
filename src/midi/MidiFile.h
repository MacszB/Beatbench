#pragma once

#include "model/SoundCatalog.h"

#include <juce_core/juce_core.h>

#include <map>
#include <optional>
#include <vector>

// midi.js: Standard MIDI Files (format 0, 1 and 2, and RIFF RMID) read in musical time (ticks), the
// parts of a file with a guess at what each one is, and the import that turns them into channels,
// notes and patterns of the project (the web app's rules, so a file imports the same in both).
namespace bb::midi
{
struct Note
{
    double t0 = 0, t1 = 0; // ticks
    int key = 60, vel = 100, ch = 0, tr = 0, prog = 0;
    bool set = false;      // a program change came before it
    double b0 = 0, b1 = 0; // pitch bend (semitones) where it starts and just before it ends
};

struct File
{
    int format = 1, ppq = 0, tracks = 0;
    double tps = 0; // SMPTE ticks per second (when ppq is 0)
    std::map<int, juce::String> names, insts;
    std::vector<Note> notes;
    std::optional<double> tempo; // BPM (the first tempo)
    int tempoN = 0;              // how many different tempos
    std::optional<std::pair<int, int>> sig; // numerator, denominator
    std::optional<std::pair<int, int>> key; // sharps (-7..7), minor
    double lenT = 0;
};

// B.midiParse
juce::Result parse (const juce::MemoryBlock& data, File& out);
bool isMidiFile (const juce::File& f);
extern const char* const gmNames[128];

struct Part
{
    int i = 0, tr = 0, ch = 0;
    std::vector<Note> notes;
    bool drum = false, set = false;
    int prog = 0, lo = 127, hi = 0, med = 60;
    juce::String label, inst;
    double poly = 0, avgLen = 0;
    bool use = true;
    juce::String dest; // kit, kitmine, p:<piece>, c:<category>, ch:<channel id>
};
std::vector<Part> partsOf (const File& m, double bpm);
juce::String guess (const Part& pt);
juce::String destLabel (const Part& pt, const juce::String& dest, const juce::var& project);
std::vector<std::pair<juce::String, juce::String>> destOptions (const Part& pt, const juce::var& project); // (value, label)
juce::String keyName (std::pair<int, int> key);
int barsOf (const File& m, double bpm);

struct Options
{
    juce::String mode = "project"; // project | channel (into one channel's notes)
    juce::String ch;               // channel mode: the channel
    juce::String name;             // the file's name (patterns are named for it)
    std::optional<std::pair<double, int>> at; // dropped on the playlist: (step, track)
    bool tempo = false, key = false, place = false, trim = true, replace = false;
    double quant = 0, len = 0;     // steps (0: keep the feel / auto)
    juce::String group = "together"; // together | parts
};

struct Result
{
    juce::String err;
    int channels = 0, notes = 0, patterns = 0, sections = 0, bars = 0, grew = 0;
    double len = 0, at = 0;
    bool placed = false, cut = false;
    std::optional<double> bpm;
    juce::String key, pattern;
    juce::String firstNewChannel;
};

// midi.js voicesOf: what a part sounds like with what it would become, for the Listen button: its
// first four bars, each sound's notes in seconds from the first bar. dest "roll" (channel mode) plays
// rollCh. secs: how long the four bars last; sec: one step; first: the first bar's step.
struct PreviewNote
{
    double t = 0, p = 60, d = .2, v = .8, b = 0;
};
struct PreviewVoice
{
    juce::String type;
    std::vector<PreviewNote> notes;
};
struct Preview
{
    std::vector<PreviewVoice> voices;
    double first = 0, secs = 0, sec = .125;
};
Preview voicesOf (const Part& pt, const File& m, const juce::var& project, const juce::String& rollCh = {},
                  const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());

// B.midiImport (with finishUp): changes the project in place (commit before calling)
Result import (juce::var& project, const File& m, const std::vector<Part>& parts, const Options& o,
               const model::SoundCatalog& sounds = model::SoundCatalog::builtIn());
} // namespace bb::midi
