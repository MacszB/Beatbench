#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>

// Where the song is, for the plug-ins: a stutter, an echo or a trance gate keeps time with it. Render thread.
namespace bb::engine
{
struct SongTime
{
    double bpm = 120;
    bool playing = false;
    double step = 0;            // sixteenths, at the start of the block (it runs on evenly: swing moves notes, not the time)
    double first = 0;           // where it began to play
    double from = 0, to = 0;    // what repeats (to: 0, nothing does)
    bool wrapped = false;       // it has been round once or more

    // late: the sound a plug-in gets is this many seconds behind (the plug-ins before it take time)
    juce::AudioPlayHead::PositionInfo at (double sampleRate, double late) const
    {
        const double stepSec = 15 / std::max (1.0, bpm);
        double s = step - late / stepSec;
        const bool loops = to > from;
        const double low = wrapped && loops ? from : first;
        if (wrapped && loops && s < from)
            s = to - std::fmod (from - s, to - from);
        const bool on = playing && s >= low - 1e-9; // (the moment before the first step isn't the song yet)
        s = std::max (s, on ? low : 0.0);
        juce::AudioPlayHead::PositionInfo p;
        p.setBpm (bpm);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        p.setIsPlaying (on);
        p.setIsRecording (false);
        p.setPpqPosition (s / 4);
        p.setPpqPositionOfLastBarStart (std::floor (s / 16) * 4);
        p.setBarCount (static_cast<juce::int64> (std::floor (s / 16)));
        p.setTimeInSeconds (s * stepSec);
        p.setTimeInSamples (static_cast<juce::int64> (std::llround (s * stepSec * sampleRate)));
        p.setIsLooping (loops);
        if (loops)
            p.setLoopPoints (juce::AudioPlayHead::LoopPoints { from / 4, to / 4 });
        return p;
    }
};

// What a hosted plug-in asks for the time
class PluginClock final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return now; }
    PositionInfo now = SongTime().at (48000, 0);
};
} // namespace bb::engine
