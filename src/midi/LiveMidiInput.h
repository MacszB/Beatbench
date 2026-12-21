#pragma once

#include "engine/LivePlayer.h"
#include "midi/MidiRoutes.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>

// Live MIDI input (plan: Live MIDI input and routing): every enabled input device at once. A message
// is routed (MidiRoutes) on the device's own thread against a snapshot of the project's routes, and
// its notes go straight to the live player's queue. Note-offs reach the notes their note-on started
// (tracked per device, MIDI channel and key), even if the routes or the selection change meanwhile;
// the sustain pedal holds them. What came in is also kept for the message thread: the activity
// light, recording and Learn split.
namespace bb::midi
{
class LiveMidiInput final : private juce::MidiInputCallback
{
public:
    explicit LiveMidiInput (engine::LivePlayer& player);
    ~LiveMidiInput() override;

    struct Device
    {
        juce::String id, name;
        bool enabled = true, open = false;
    };
    std::vector<Device> devices() const;
    void setDisabled (const juce::StringArray& deviceIds); // the switches in Settings > MIDI
    void refresh();                                         // opens enabled devices (call when devices may have changed)

    // Message thread, after every project change: the routes, the playable channels and the selection.
    void setProject (const juce::var& project);

    // A message from a device (the callback calls this; the self-test does too). Any thread.
    void handle (const juce::String& deviceId, const juce::String& deviceName, const juce::MidiMessage& m, double timeMs);
    void panic(); // every live note off

    // Message thread: what came in since the last call.
    struct Seen
    {
        juce::String deviceId, deviceName;
        int channel = 1, note = 60;
        double velocity = 0;
        bool on = true;
        double timeMs = 0;
        std::vector<std::pair<juce::String, int>> targets; // (channel id, note played)
        juce::uint32 firstKey = 0;
    };
    std::vector<Seen> takeSeen();

    // MIDI learn: controller moves (and notes while learning, or notes that are mapped) for the message
    // thread, instead of being played
    struct Control
    {
        juce::String deviceId, deviceName;
        int channel = 1;
        bool note = false;
        int number = 0, value = 0; // value: 0..127 (a note: its velocity, 0 when let go)
    };
    std::vector<Control> takeControls();
    void setLearning (bool on) noexcept { learning = on; }
    void setMappedNotes (std::vector<std::pair<juce::String, int>> deviceAndNote); // ("" = any device)
    // the channels a device's MIDI channel plays (any key): for the mod wheel. Any thread.
    juce::StringArray targetsOf (const juce::String& deviceId, const juce::String& deviceName, int midiChannel) const;

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m) override;
    void off (const juce::String& dev, int ch, int note, double timeMs);
    struct Table
    {
        std::vector<Route> routes;
        juce::StringArray channels;
        juce::String selected;
    };
    engine::LivePlayer& player;
    std::atomic<std::shared_ptr<const Table>> table;
    std::atomic<juce::uint32> nextKey { 0 };

    mutable std::mutex lock; // devices' threads and the message thread
    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    juce::StringArray disabled;
    std::map<juce::String, std::vector<std::pair<juce::uint32, Seen>>> held; // "dev|ch|note" -> keys sounding
    std::map<juce::String, std::vector<juce::String>> pedalHeld;            // "dev|ch" -> notes let go while the pedal was down
    std::map<juce::String, bool> pedal;
    std::map<juce::String, int> wheel;            // "dev|ch" -> the pitch wheel (0..16383, 8192 = centre)
    std::map<juce::uint32, double> bendRangeOf;    // a sounding key -> its route's bend range (semitones)
    void bendKey (juce::uint32 key, double range, int wheelValue);
    std::vector<std::pair<juce::uint32, juce::String>> releasing; // let-go keys still fading, with their "dev|ch"
    std::vector<Seen> seen;
    std::vector<Control> controls;
    std::vector<std::pair<juce::String, int>> mappedNotes;
    std::atomic<bool> learning { false };
    bool isMapped (const juce::String& deviceName, int note) const;
};
} // namespace bb::midi
