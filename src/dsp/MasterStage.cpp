#include "dsp/MasterStage.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr float room = 4; // the clipper's curve reaches four times full scale (+12 dB)
float dbToGain (double db) { return static_cast<float> (std::pow (10.0, db / 20)); }
} // namespace

void MasterStage::prepare (double sampleRate)
{
    sr = sampleRate;
    const std::array<std::pair<Biquad::Type, float>, 4> kinds { { { Biquad::Type::lowshelf, 90.0f }, { Biquad::Type::peaking, 300.0f }, { Biquad::Type::peaking, 3000.0f }, { Biquad::Type::highshelf, 9000.0f } } };
    for (size_t i = 0; i < 4; ++i)
    {
        filters[i].setType (kinds[i].first);
        filters[i].frequency.setValue (kinds[i].second);
        filters[i].Q.setValue (.7f);
        filters[i].prepare (sr);
    }
    sideLow.setType (Biquad::Type::highpass);
    sideLow.frequency.setValue (110);
    sideLow.Q.setValue (-3.0103f);
    sideLow.prepare (sr);
    gain.prepare (sr);
    clip.setOversample (WaveShaper::Oversample::x4);
    ahead = std::max (32, static_cast<int> (std::lround (sr * .0015)));
    for (auto& l : line)
        l.assign (static_cast<size_t> (ahead), 0.0f);
    box.assign (static_cast<size_t> (ahead), 1.0f);
    low.assign (static_cast<size_t> (ahead) + 2, {});
    release = static_cast<float> (1 - std::exp (-1 / (sr * .06)));
    slowIn = static_cast<float> (1 - std::exp (-1 / (sr * .12)));
    slowOut = static_cast<float> (1 - std::exp (-1 / (sr * .6)));
    for (size_t p = 0; p < 3; ++p)
        for (int i = 0; i < 12; ++i)
        {
            const double x = i - 5 - (static_cast<double> (p) + 1) * .25, w = .5 + .5 * std::cos (pi * x / 6.5);
            between[p][static_cast<size_t> (i)] = static_cast<float> (std::sin (pi * x) / (pi * x) * w);
        }
    reset();
    const auto s = now;
    now.ceiling = 99; // (so everything is set again)
    set (s);
}

void MasterStage::reset()
{
    for (auto& f : filters)
        f.reset();
    sideLow.reset();
    clip.reset();
    for (auto& l : line)
        std::fill (l.begin(), l.end(), 0.0f);
    std::fill (box.begin(), box.end(), 1.0f);
    boxSum = static_cast<double> (box.size());
    lowFrom = lowCount = 0;
    count = 0;
    at = 0;
    held = slow = 1;
    shownDb = 0;
    past = {};
}

void MasterStage::set (const Settings& s, double time, bool glide)
{
    if (s == now)
        return;
    const auto move = [time, glide] (AutomatedParam& p, float v)
    {
        if (glide)
            p.setTargetAtTime (v, time, .03);
        else
            p.setValue (v);
    };
    for (size_t i = 0; i < 4; ++i)
        move (filters[i].gain, static_cast<float> (s.eq[i]));
    move (gain, dbToGain (s.gain));
    if (s.ceiling != now.ceiling)
    {
        ceil = dbToGain (s.ceiling - .1); // (what the estimate between samples can miss)
        // up to the ceiling nothing changes; above it, hits are rounded off, 3 dB over at most
        const float from = ceil, most = ceil * 1.413f;
        std::vector<float> curve (8193);
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const float x = (static_cast<float> (i) / 4096 - 1) * room, a = std::abs (x);
            curve[i] = std::copysign (a <= from ? a : from + (most - from) * std::tanh ((a - from) / (most - from)), x);
        }
        clip.setCurve (curve.data(), static_cast<int> (curve.size()));
    }
    now = s;
}

int MasterStage::latency() const noexcept
{
    // the 4x over-sampling (both ways), the look-ahead and the look between the samples
    return UpSampler2x::latencyFrames() + UpSampler2x::latencyFrames() / 2 + DownSampler2x::latencyFrames() / 2 + DownSampler2x::latencyFrames() / 4 + ahead - 1 + 6;
}

void MasterStage::process (float* left, float* right, int n) noexcept
{
    float* io[2] { left, right };
    for (auto& f : filters)
        f.process (io, io, 2, n);
    float side[quantum], g[quantum];
    float* s1[1] { side };
    for (int i = 0; i < n; ++i)
        side[i] = .5f * (left[i] - right[i]);
    sideLow.process (s1, s1, 1, n);
    gain.process (g, n);
    for (int i = 0; i < n; ++i)
    {
        const float m = .5f * (left[i] + right[i]);
        left[i] = std::clamp ((m + side[i]) * g[i] / room, -1.0f, 1.0f);
        right[i] = std::clamp ((m - side[i]) * g[i] / room, -1.0f, 1.0f);
    }
    clip.process (io, io, 2, n);
    float deepest = 1;
    for (int i = 0; i < n; ++i)
    {
        // the highest point around the sample six back, also between the samples
        float peak = 0, x[2];
        for (size_t c = 0; c < 2; ++c)
        {
            auto& h = past[c];
            h[static_cast<size_t> (count & 15)] = io[c][i];
            x[c] = h[static_cast<size_t> ((count - 6) & 15)];
            peak = std::max (peak, std::abs (x[c]));
            if (std::abs (x[c]) + std::abs (h[static_cast<size_t> ((count - 5) & 15)]) > ceil * .7f)
                for (auto& b : between)
                {
                    float y = 0;
                    for (int j = 0; j < 12; ++j)
                        y += b[static_cast<size_t> (j)] * h[static_cast<size_t> ((count - 11 + j) & 15)];
                    peak = std::max (peak, std::abs (y));
                }
        }
        float want = peak > ceil ? ceil / peak : 1.0f;
        // it lets go quickly after a single hit, slowly when it has been working for a while (no pumping)
        slow += (want < slow ? slowIn : slowOut) * (want - slow);
        held += release * (std::min (slow, want) - held);
        held = want = std::min (held, want);
        // the smallest within the look-ahead, then smoothed over the same length: it's down before the peak gets there
        while (lowCount > 0 && low[(lowFrom + lowCount - 1) % low.size()].second >= want)
            --lowCount;
        low[(lowFrom + lowCount++) % low.size()] = { count, want };
        if (low[lowFrom].first <= count - ahead)
        {
            lowFrom = (lowFrom + 1) % low.size();
            --lowCount;
        }
        const auto k = static_cast<size_t> (at);
        const float smallest = low[lowFrom].second;
        boxSum += static_cast<double> (smallest) - static_cast<double> (box[k]);
        box[k] = smallest;
        const float gr = std::min (1.0f, static_cast<float> (boxSum / ahead));
        deepest = std::min (deepest, gr);
        const auto out = static_cast<size_t> ((at + 1) % ahead); // the oldest
        for (size_t c = 0; c < 2; ++c)
        {
            line[c][k] = x[c];
            io[c][i] = line[c][out] * gr;
        }
        at = static_cast<int> (out);
        ++count;
    }
    shownDb = 20 * std::log10 (std::max (deepest, 1e-4f));
}
} // namespace bb::dsp
