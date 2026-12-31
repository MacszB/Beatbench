#pragma once

#include "graph/Graph.h"

// A line for the piano roll: its notes, and an instrument made of its own sound to play them, so that it sounds like the graph
// and can still be edited note by note.
namespace bb::graph
{
struct Voice
{
    std::vector<float> sound;
    double sampleRate = 44100;
    int root = 60;          // the note it is
    double fine = 0;        // cents
    double gain = 0;        // dB
    bool holds = false;     // a steady tone that sounds for as long as the note is; else one hit, with its slide in it
    double loopFrom = 0, loopTo = 1; // (parts of the sound)
    double attack = 0, decay = .3, sustain = 1; // seconds, and a part of 1
    double beats = 0;       // more than 0: it is this long at any tempo
    std::vector<Score::Note> notes;
};
// Mostly one. A line whose hits really differ (an 808 that slides once) has one for each kind, three at most; none: it is silent.
std::vector<Voice> voices (const Score& s, int line, double sampleRate = 44100);
void applyTo (const juce::var& samplerChannel, const Voice& v); // its sampler settings; the sound itself is stored by the caller
} // namespace bb::graph
