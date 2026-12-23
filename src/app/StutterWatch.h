#pragma once

// What to do when playback stutters (the renderer falls behind on a slow or busy computer): first more room for the
// audio, then less drawing, and when both are already on, say that the computer is too busy.
namespace bb::app
{
class StutterWatch
{
public:
    enum class Do { nothing, stable, light, tooBusy };

    // Called often; looks every 2 s. gaps: the player's count of short blocks so far.
    Do check (double nowMs, int gaps, bool playing, bool stableOn, bool lightOn)
    {
        if (nowMs - lastMs <= 2000)
            return Do::nothing;
        lastMs = nowMs;
        const int fresh = gaps - seen;
        seen = gaps;
        if (! playing || fresh < 3)
        {
            bad = 0;
            return Do::nothing;
        }
        if (! stableOn)
            return Do::stable;
        if (! lightOn)
            return Do::light;
        // everything that helps is on: said when it goes on (two looks running), and not again for five minutes
        if (++bad < 2 || nowMs - saidMs < 5 * 60000.0)
            return Do::nothing;
        saidMs = nowMs;
        return Do::tooBusy;
    }

private:
    double lastMs = 0, saidMs = -1e12;
    int seen = 0, bad = 0;
};
} // namespace bb::app
