#pragma once

#include "engine/SongTime.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <memory>
#include <vector>

// A VST3 instrument on a channel (plan: Phase 9). One plug-in instance per channel, made and prepared
// on the message thread; the renderer gives it the channel's notes as MIDI, a quantum at a time, and
// adds what it plays into the channel's strip like any other sound.
namespace bb::engine
{
class PluginVoice
{
public:
    // inst: created and prepared (prepareToPlay at the device rate, blocks of 128) on the message thread
    explicit PluginVoice (std::unique_ptr<juce::AudioPluginInstance> inst);
    ~PluginVoice();
    juce::AudioPluginInstance& instance() noexcept { return *plugin; }

    // Render thread: a note (seconds; its pitch bend in semitones glides over it, sent as the pitch
    // wheel at the usual 2-semitone range), and live MIDI now.
    void note (double t, int pitch, double duration, double velocity, double bend);
    void liveNoteOn (double t, int pitch, double velocity, juce::uint32 key);
    void liveNoteOff (double t, juce::uint32 key);
    void liveBend (double t, double cents);
    void allNotesOff (double t); // Stop and Panic
    void reset(); // before another render: nothing sounds, nothing is waiting
    bool holds (juce::uint32 key) const { return liveKeys.count (key) != 0; }
    // the quantum from t0: plays the events due in it and adds the output into l / r
    void process (double t0, double sampleRate, float* l, float* r, int n, const SongTime& song = {});

private:
    struct Event
    {
        double t;
        juce::MidiMessage m;
    };
    PluginClock clock; // (it outlives the plug-in that asks it)
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::vector<Event> events; // in time order
    std::map<juce::uint32, int> liveKeys; // key -> the note it plays
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;
    void add (double t, const juce::MidiMessage& m);
};

// what the renderer reads: channel id -> its plug-in (the app replaces the whole map)
using PluginVoices = std::map<juce::String, std::shared_ptr<PluginVoice>>;
} // namespace bb::engine
