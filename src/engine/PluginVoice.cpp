#include "engine/PluginVoice.h"

#include <algorithm>
#include <cmath>

namespace bb::engine
{
PluginVoice::PluginVoice (std::unique_ptr<juce::AudioPluginInstance> inst) : plugin (std::move (inst))
{
    const int chans = std::max (2, std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()));
    buf.setSize (chans, 128);
    midi.ensureSize (4096);
    plugin->setPlayHead (&clock);
    events.reserve (512);
}

PluginVoice::~PluginVoice() = default;

void PluginVoice::add (double t, const juce::MidiMessage& m)
{
    // kept in time order; at the same time, the order they came in
    auto it = std::upper_bound (events.begin(), events.end(), t, [] (double x, const Event& e) { return x < e.t; });
    events.insert (it, { t, m });
}

void PluginVoice::note (double t, int pitch, double duration, double velocity, double bend)
{
    const int p = std::clamp (pitch, 0, 127);
    const auto vel = static_cast<juce::uint8> (std::clamp (juce::roundToInt (velocity * 127), 1, 127));
    if (bend != 0)
    {
        // the bend glides over the note: the wheel moves in 12 steps, then goes back to the middle
        for (int k = 0; k <= 12; ++k)
        {
            const double semis = std::clamp (bend * k / 12, -2.0, 2.0);
            add (t + duration * k / 12 * .999, juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + juce::roundToInt (semis / 2 * 8191))));
        }
        add (t + duration + 1e-4, juce::MidiMessage::pitchWheel (1, 8192));
    }
    add (t, juce::MidiMessage::noteOn (1, p, vel));
    add (t + std::max (.005, duration), juce::MidiMessage::noteOff (1, p));
}

void PluginVoice::liveNoteOn (double t, int pitch, double velocity, juce::uint32 key)
{
    const int p = std::clamp (pitch, 0, 127);
    liveKeys[key] = p;
    add (t, juce::MidiMessage::noteOn (1, p, static_cast<juce::uint8> (std::clamp (juce::roundToInt (velocity * 127), 1, 127))));
}

void PluginVoice::liveNoteOff (double t, juce::uint32 key)
{
    auto it = liveKeys.find (key);
    if (it == liveKeys.end())
        return;
    add (t, juce::MidiMessage::noteOff (1, it->second));
    liveKeys.erase (it);
}

void PluginVoice::liveBend (double t, double cents)
{
    add (t, juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + juce::roundToInt (std::clamp (cents / 200, -1.0, 1.0) * 8191))));
}

void PluginVoice::reset()
{
    events.clear();
    liveKeys.clear();
    plugin->reset();
}

void PluginVoice::allNotesOff (double t)
{
    // what is not started yet goes; what sounds stops
    events.erase (std::remove_if (events.begin(), events.end(), [t] (const Event& e) { return e.t >= t && e.m.isNoteOn(); }), events.end());
    liveKeys.clear();
    add (t, juce::MidiMessage::allNotesOff (1));
    add (t, juce::MidiMessage::pitchWheel (1, 8192));
}

void PluginVoice::process (double t0, double sr, float* l, float* r, int n, const SongTime& song)
{
    midi.clear();
    clock.now = song.at (sr, 0);
    const double t1 = t0 + n / sr;
    size_t k = 0;
    for (; k < events.size() && events[k].t < t1; ++k)
        midi.addEvent (events[k].m, std::clamp (static_cast<int> ((events[k].t - t0) * sr), 0, n - 1));
    events.erase (events.begin(), events.begin() + static_cast<std::ptrdiff_t> (k));
    buf.setSize (buf.getNumChannels(), n, false, false, true);
    buf.clear();
    plugin->processBlock (buf, midi);
    const auto* bl = buf.getReadPointer (0);
    const auto* br = buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0);
    for (int i = 0; i < n; ++i)
    {
        l[i] += bl[i];
        r[i] += br[i];
    }
}
} // namespace bb::engine
