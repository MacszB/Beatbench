#pragma once

#include <array>
#include <cstddef>
#include <limits>

namespace bb::dsp
{
// A Web Audio AudioParam: an intrinsic value plus a timeline of automation events,
// computed per sample as the Web Audio spec (section 1.6, "Computation of Value")
// describes, so ported envelopes sound the same:
//   setValueAtTime, linearRampToValueAtTime, exponentialRampToValueAtTime,
//   setTargetAtTime, setValueCurveAtTime, cancelScheduledValues, cancelAndHoldAtTime.
// Audio-rate inputs (an oscillator connected to a param) are added per sample by the
// caller through `process (..., modulation)`; the sum is clamped to [min, max].
//
// Real-time safe: events live in a fixed array (no allocation); value curves keep a
// pointer to caller-owned data that must outlive the event. Scheduling and processing
// happen on the same thread (the audio thread, or an offline render).
class AutomatedParam
{
public:
    static constexpr int maxEvents = 64;

    explicit AutomatedParam (float defaultValue = 0.0f,
                             float minValue = -std::numeric_limits<float>::max(),
                             float maxValue = std::numeric_limits<float>::max()) noexcept;

    // Sample rate and the time of the next sample to be processed (seconds).
    void prepare (double sampleRate, double startTime = 0.0) noexcept;
    double currentTime() const noexcept { return now; }

    // AudioParam.value: setting it sets the intrinsic value used when no event applies
    // (and, like browsers, a setValueAtTime at the current time); reading it gives the
    // value of the last processed sample.
    void setValue (float v) noexcept;
    float getValue() const noexcept { return lastValue; }
    float defaultValue() const noexcept { return defValue; }

    // The automation methods. Times before the current time are clamped to it, as in
    // the spec. Each returns false when the event is refused (bad arguments, full list).
    bool setValueAtTime (float value, double time) noexcept;
    bool linearRampToValueAtTime (float value, double endTime) noexcept;
    bool exponentialRampToValueAtTime (float value, double endTime) noexcept; // value != 0
    bool setTargetAtTime (float target, double startTime, double timeConstant) noexcept;
    bool setValueCurveAtTime (const float* values, int numValues, double startTime, double duration) noexcept;
    void cancelScheduledValues (double cancelTime) noexcept;
    void cancelAndHoldAtTime (double cancelTime) noexcept;

    bool hasAutomation() const noexcept { return numEvents > 0; }

    // Fills out[0..n) with the computed value of the next n samples (a-rate) and advances
    // the time. `modulation` (may be null) is added per sample before clamping. Returns
    // true when every value is the same (callers can then skip per-sample work).
    bool process (float* out, int n, const float* modulation = nullptr) noexcept;

    // k-rate: the value at the start of the next block, then advances n samples.
    float processKRate (int n) noexcept;

    // The value the timeline gives at time t (no inputs, no clamping). For tests and
    // for reading the value "now" when scheduling.
    double valueAt (double t) const noexcept;

private:
    enum class Type { setValue, linearRamp, exponentialRamp, setTarget, valueCurve, cancelHold };
    struct Event
    {
        Type type = Type::setValue;
        double time = 0.0;      // event time (end time for ramps)
        double value = 0.0;     // value (target for setTarget)
        double timeConstant = 0.0;
        double duration = 0.0;  // value curves
        const float* curve = nullptr;
        int curveLength = 0;
        double callTime = 0.0;  // when a ramp was scheduled (its start without an earlier event)
        double callValue = 0.0; // the value then
    };

    // The closed-form piece of the timeline that holds from `from` until `until`.
    struct Segment
    {
        enum class Kind { constant, linear, exponential, target, curve } kind = Kind::constant;
        double t0 = 0.0, v0 = 0.0, t1 = 0.0, v1 = 0.0, tau = 0.0;
        const float* curve = nullptr;
        int curveLength = 0;
        double duration = 0.0;
        double until = std::numeric_limits<double>::infinity();
        double evaluate (double t) const noexcept;
    };

    static bool isRamp (Type t) noexcept { return t == Type::linearRamp || t == Type::exponentialRamp; }
    bool insert (const Event& e) noexcept;
    double startOf (int index, int count, double& v0) const noexcept; // when event `index` starts, its V0
    Segment segmentAt (double t, int count) const noexcept;           // using events [0, count)
    double valueAtPrefix (double t, int count) const noexcept;
    void dropPastEvents() noexcept;
    void advance (int numSamples) noexcept;

    std::array<Event, maxEvents> events {};
    int numEvents = 0;
    Segment cached;
    bool cacheValid = false;
    double sr = 48000.0, now = 0.0, startSeconds = 0.0;
    long long samplesDone = 0;
    float defValue, minValue, maxValue, intrinsic, lastValue;
};
} // namespace bb::dsp
