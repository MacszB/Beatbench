#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <functional>

// B.pan's glide: a middle-drag that is let go while moving keeps moving the view, slowing down.
// track() during the drag (screen position, time), release() when the button comes up.
namespace bb::ui
{
class Glide final : private juce::Timer
{
public:
    std::function<void (double dx, double dy)> scrollBy; // moves the view by this many pixels

    void track (juce::Point<float> screen, double ms)
    {
        if (lastMs > 0 && ms > lastMs)
        {
            const double dt = ms - lastMs;
            // px per ms, smoothed over the last few moves
            vx = vx * .5 + (screen.x - last.x) / dt * .5;
            vy = vy * .5 + (screen.y - last.y) / dt * .5;
        }
        last = screen;
        lastMs = ms;
    }
    void release (double ms)
    {
        if (ms - lastMs > 80) // held still before letting go: no glide
            vx = vy = 0;
        lastMs = 0;
        if (std::hypot (vx, vy) > .05)
            startTimerHz (60);
    }
    void stop()
    {
        stopTimer();
        vx = vy = 0;
        lastMs = 0;
    }

private:
    void timerCallback() override
    {
        // the view follows the hand: moving the mouse right moves the content right (scroll left)
        if (scrollBy)
            scrollBy (-vx * 16.7, -vy * 16.7);
        vx *= .9;
        vy *= .9;
        if (std::hypot (vx, vy) < .02)
            stop();
    }
    juce::Point<float> last;
    double lastMs = 0, vx = 0, vy = 0;
};
} // namespace bb::ui
