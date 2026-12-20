#include "dsp/AutomatedParam.h"

#include <algorithm>
#include <cmath>

namespace bb::dsp
{
namespace
{
constexpr double infinity = std::numeric_limits<double>::infinity();

} // namespace

double AutomatedParam::Segment::evaluate (double t) const noexcept
{
    switch (kind)
    {
        case Kind::constant:
            return v0;
        case Kind::linear:
            if (t >= t1 || t1 <= t0) return v1;
            return v0 + (v1 - v0) * (t - t0) / (t1 - t0);
        case Kind::exponential:
            if (t >= t1) return v1;
            if (v0 == 0.0 || (v0 < 0) != (v1 < 0)) return v0; // spec: hold V0 until T1
            if (t1 <= t0) return v1;
            return v0 * std::pow (v1 / v0, (t - t0) / (t1 - t0));
        case Kind::target:
            if (tau <= 0.0) return v1;
            return v1 + (v0 - v1) * std::exp (-(t - t0) / tau);
        case Kind::curve:
        {
            const double rel = t - t0;
            if (rel >= duration) return curve[curveLength - 1];
            const double step = duration / (curveLength - 1);
            const int k = static_cast<int> (std::floor (rel / step));
            if (k < 0) return curve[0];
            if (k >= curveLength - 1) return curve[curveLength - 1];
            return curve[k] + (curve[k + 1] - curve[k]) * (rel - k * step) / step;
        }
    }
    return v0;
}

AutomatedParam::AutomatedParam (float def, float minV, float maxV) noexcept
    : defValue (def), minValue (minV), maxValue (maxV), intrinsic (def), lastValue (def)
{
}

void AutomatedParam::prepare (double sampleRate, double startTime) noexcept
{
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    startSeconds = startTime;
    samplesDone = 0;
    now = startTime;
    cacheValid = false;
}

void AutomatedParam::advance (int n) noexcept
{
    // whole samples, so sample k is at exactly startTime + k / sr (no drift)
    samplesDone += n;
    now = startSeconds + static_cast<double> (samplesDone) / sr;
}

void AutomatedParam::setValue (float v) noexcept
{
    intrinsic = v;
    lastValue = std::clamp (v, minValue, maxValue);
    cacheValid = false;
    if (numEvents > 0)
        setValueAtTime (v, now);
}

bool AutomatedParam::insert (const Event& e) noexcept
{
    if (numEvents >= maxEvents || ! std::isfinite (e.time))
        return false;
    // Sorted by time; a new event goes after existing events at the same time.
    int at = numEvents;
    while (at > 0 && events[static_cast<size_t> (at - 1)].time > e.time)
        --at;
    for (int k = numEvents; k > at; --k)
        events[static_cast<size_t> (k)] = events[static_cast<size_t> (k - 1)];
    events[static_cast<size_t> (at)] = e;
    ++numEvents;
    cacheValid = false;
    return true;
}

bool AutomatedParam::setValueAtTime (float value, double time) noexcept
{
    Event e;
    e.type = Type::setValue;
    e.time = std::max (time, now);
    e.value = value;
    return insert (e);
}

bool AutomatedParam::linearRampToValueAtTime (float value, double endTime) noexcept
{
    Event e;
    e.type = Type::linearRamp;
    e.time = std::max (endTime, now);
    e.value = value;
    e.callTime = now;
    e.callValue = valueAt (now);
    return insert (e);
}

bool AutomatedParam::exponentialRampToValueAtTime (float value, double endTime) noexcept
{
    if (value == 0.0f) // JavaScript throws a RangeError
        return false;
    Event e;
    e.type = Type::exponentialRamp;
    e.time = std::max (endTime, now);
    e.value = value;
    e.callTime = now;
    e.callValue = valueAt (now);
    return insert (e);
}

bool AutomatedParam::setTargetAtTime (float targetValue, double startTime, double timeConstant) noexcept
{
    if (timeConstant < 0.0)
        return false;
    Event e;
    e.type = Type::setTarget;
    e.time = std::max (startTime, now);
    e.value = targetValue;
    e.timeConstant = timeConstant;
    return insert (e);
}

bool AutomatedParam::setValueCurveAtTime (const float* values, int numValues, double startTime, double duration) noexcept
{
    if (values == nullptr || numValues < 2 || ! (duration > 0.0))
        return false;
    Event e;
    e.type = Type::valueCurve;
    e.time = std::max (startTime, now);
    e.duration = duration;
    e.curve = values;
    e.curveLength = numValues;
    e.value = values[numValues - 1];
    return insert (e);
}

void AutomatedParam::cancelScheduledValues (double cancelTime) noexcept
{
    cancelTime = std::max (cancelTime, now);
    int keep = 0;
    for (int k = 0; k < numEvents; ++k)
        if (events[static_cast<size_t> (k)].time < cancelTime)
            events[static_cast<size_t> (keep++)] = events[static_cast<size_t> (k)];
    numEvents = keep;
    cacheValid = false;
}

void AutomatedParam::cancelAndHoldAtTime (double cancelTime) noexcept
{
    cancelTime = std::max (cancelTime, now);
    const double held = valueAt (cancelTime);

    // A ramp under way at cancelTime becomes the same ramp ending at cancelTime with the
    // value it had reached; anything else holds that value from cancelTime.
    Type type = Type::setValue;
    double rampT0 = now, rampV0 = valueAt (now);
    for (int k = 0; k < numEvents; ++k)
    {
        const auto& e = events[static_cast<size_t> (k)];
        if (e.time >= cancelTime)
        {
            if (isRamp (e.type))
            {
                double v0 = 0.0;
                const double t0 = startOf (k, numEvents, v0);
                if (t0 < cancelTime)
                {
                    type = e.type;
                    rampT0 = t0;
                    rampV0 = v0;
                }
            }
            break;
        }
    }
    cancelScheduledValues (cancelTime);
    Event e;
    e.type = type;
    e.time = cancelTime;
    e.value = held;
    e.callTime = rampT0; // used only if no event is left before it
    e.callValue = rampV0;
    insert (e);
}

// When event k starts, and for ramps their start value V0:
// - a ramp starts at the previous event's time (a value curve's end) with the value that
//   event holds; with no previous event, at the time and value when it was scheduled;
// - after a setTarget the ramp replaces it (spec), starting from the value just before it.
double AutomatedParam::startOf (int k, int count, double& v0) const noexcept
{
    const auto& e = events[static_cast<size_t> (k)];
    v0 = 0.0;
    if (! isRamp (e.type))
        return e.time;
    if (k == 0)
    {
        v0 = e.callValue;
        return e.callTime;
    }
    const auto& prev = events[static_cast<size_t> (k - 1)];
    switch (prev.type)
    {
        case Type::setTarget:
        {
            double unused = 0.0;
            const double t0 = startOf (k - 1, count, unused);
            v0 = valueAtPrefix (t0, k - 1);
            return t0;
        }
        case Type::valueCurve:
            v0 = prev.curve[prev.curveLength - 1];
            return prev.time + prev.duration;
        case Type::setValue:
        case Type::linearRamp:
        case Type::exponentialRamp:
        case Type::cancelHold:
            break;
    }
    v0 = prev.value;
    return prev.time;
}

AutomatedParam::Segment AutomatedParam::segmentAt (double t, int count) const noexcept
{
    Segment s;
    s.kind = Segment::Kind::constant;
    s.v0 = intrinsic;

    // The latest event that has started by t, and the first start after t.
    int active = -1;
    double activeStart = 0.0, activeV0 = 0.0, nextStart = infinity;
    for (int k = 0; k < count; ++k)
    {
        double v0 = 0.0;
        const double start = startOf (k, count, v0);
        if (start <= t)
        {
            active = k;
            activeStart = start;
            activeV0 = v0;
            nextStart = infinity;
        }
        else
        {
            nextStart = std::min (nextStart, start);
        }
    }
    s.until = nextStart;
    if (active < 0)
        return s;

    const auto& e = events[static_cast<size_t> (active)];
    switch (e.type)
    {
        case Type::setValue:
        case Type::cancelHold:
            s.v0 = e.value;
            break;
        case Type::linearRamp:
        case Type::exponentialRamp:
            if (t >= e.time)
            {
                s.v0 = e.value;
                break;
            }
            s.kind = e.type == Type::linearRamp ? Segment::Kind::linear : Segment::Kind::exponential;
            s.t0 = activeStart;
            s.v0 = activeV0;
            s.t1 = e.time;
            s.v1 = e.value;
            s.until = std::min (s.until, e.time);
            break;
        case Type::setTarget:
            s.kind = Segment::Kind::target;
            s.t0 = e.time;
            s.v0 = valueAtPrefix (e.time, active); // the value just before it starts
            s.v1 = e.value;
            s.tau = e.timeConstant;
            break;
        case Type::valueCurve:
            if (t >= e.time + e.duration)
            {
                s.v0 = e.curve[e.curveLength - 1];
                break;
            }
            s.kind = Segment::Kind::curve;
            s.t0 = e.time;
            s.curve = e.curve;
            s.curveLength = e.curveLength;
            s.duration = e.duration;
            s.until = std::min (s.until, e.time + e.duration);
            break;
    }
    return s;
}

double AutomatedParam::valueAtPrefix (double t, int count) const noexcept
{
    return count == 0 ? static_cast<double> (intrinsic) : segmentAt (t, count).evaluate (t);
}

double AutomatedParam::valueAt (double t) const noexcept
{
    return valueAtPrefix (t, numEvents);
}

void AutomatedParam::dropPastEvents() noexcept
{
    // Event 0 stops mattering once event 1 has started, except as event 1's start value:
    // fold that into event 1 (a ramp's scheduled start) and the intrinsic value, drop it.
    while (numEvents >= 2)
    {
        double v0 = 0.0;
        const double start1 = startOf (1, numEvents, v0);
        if (start1 > now)
            break;
        const bool ramp = isRamp (events[1].type);
        const double before = ramp ? v0 : valueAtPrefix (events[1].time, 1);
        for (int k = 1; k < numEvents; ++k)
            events[static_cast<size_t> (k - 1)] = events[static_cast<size_t> (k)];
        --numEvents;
        if (ramp)
        {
            events[0].callTime = start1;
            events[0].callValue = before;
        }
        intrinsic = static_cast<float> (before);
        cacheValid = false;
    }
}

bool AutomatedParam::process (float* out, int n, const float* modulation) noexcept
{
    dropPastEvents();
    bool constant = true;

    for (int i = 0; i < n; ++i)
    {
        const double t = startSeconds + static_cast<double> (samplesDone + i) / sr;
        if (! cacheValid || t >= cached.until)
        {
            cached = segmentAt (t, numEvents);
            cacheValid = true;
        }
        const float v = cached.kind == Segment::Kind::constant ? static_cast<float> (cached.v0)
                                                                : static_cast<float> (cached.evaluate (t));
        out[i] = std::clamp (modulation != nullptr ? v + modulation[i] : v, minValue, maxValue);
        constant = constant && out[i] == out[0];
    }
    if (n > 0)
        lastValue = out[n - 1];
    advance (n);
    return constant;
}

float AutomatedParam::processKRate (int n) noexcept
{
    dropPastEvents();
    lastValue = std::clamp (static_cast<float> (valueAt (now)), minValue, maxValue);
    advance (n);
    return lastValue;
}
} // namespace bb::dsp
