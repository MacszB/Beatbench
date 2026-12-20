#include "io/Analysis.h"

#include <cmath>
#include <complex>

namespace bb::io
{
namespace
{
constexpr double floorDb = -200;
constexpr double pi = 3.14159265358979323846;

double toDb (double x) { return x > 0 ? std::max (floorDb, 20 * std::log10 (x)) : floorDb; }

void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar (1.0, -2 * pi / static_cast<double> (len));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}
} // namespace

SoundMetrics analyse (const float* x, int n, double sr)
{
    SoundMetrics m;
    m.sampleRate = sr;
    double peak = 0;
    for (int i = 0; i < n; ++i)
        peak = std::max (peak, static_cast<double> (std::abs (x[i])));
    m.peakDb = toDb (peak);

    const int w = static_cast<int> (std::lround (0.005 * sr));
    double loudest = floorDb;
    for (int start = 0; start < n; start += w)
    {
        double sum = 0;
        const int end = std::min (n, start + w);
        for (int i = start; i < end; ++i)
            sum += static_cast<double> (x[i]) * x[i];
        const double db = toDb (std::sqrt (sum / std::max (1, end - start)));
        m.envelopeDb.push_back (db);
        loudest = std::max (loudest, db);
    }
    for (int k = static_cast<int> (m.envelopeDb.size()) - 1; k >= 0; --k)
        if (m.envelopeDb[static_cast<size_t> (k)] > loudest - 60)
        {
            m.tailSeconds = (k + 1) * w / sr;
            break;
        }

    // spectral centroid over the whole sound (zero-padded to a power of two)
    size_t size = 1;
    while (size < static_cast<size_t> (n))
        size <<= 1;
    std::vector<std::complex<double>> spec (size);
    for (int i = 0; i < n; ++i)
        spec[static_cast<size_t> (i)] = x[i];
    fft (spec);
    double num = 0, den = 0;
    for (size_t k = 1; k < size / 2; ++k)
    {
        const double mag = std::abs (spec[k]);
        num += mag * (static_cast<double> (k) * sr / static_cast<double> (size));
        den += mag;
    }
    m.centroidHz = den > 0 ? num / den : 0;
    return m;
}

SoundMetrics average (const std::vector<SoundMetrics>& all)
{
    if (all.empty())
        return {};
    SoundMetrics m;
    m.sampleRate = all[0].sampleRate;
    m.runs = static_cast<int> (all.size());
    size_t windows = 0;
    for (auto& r : all)
        windows = std::max (windows, r.envelopeDb.size());
    std::vector<double> power (windows, 0.0);
    for (auto& r : all)
    {
        m.peakDb = std::max (m.peakDb, r.peakDb);
        m.centroidHz += r.centroidHz / static_cast<double> (all.size());
        m.tailSeconds += r.tailSeconds / static_cast<double> (all.size());
        for (size_t k = 0; k < r.envelopeDb.size(); ++k)
            power[k] += std::pow (10.0, r.envelopeDb[k] / 10) / static_cast<double> (all.size());
    }
    for (auto p : power)
        m.envelopeDb.push_back (p > 0 ? std::max (floorDb, 10 * std::log10 (p)) : floorDb);
    return m;
}

juce::var SoundMetrics::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("peakDb", peakDb);
    o->setProperty ("centroidHz", centroidHz);
    o->setProperty ("tailSeconds", tailSeconds);
    o->setProperty ("sampleRate", sampleRate);
    o->setProperty ("runs", runs);
    juce::Array<juce::var> env;
    for (auto d : envelopeDb)
        env.add (std::round (d * 100) / 100); // 0.01 dB is plenty
    o->setProperty ("envelopeDb", env);
    return o;
}

SoundMetrics SoundMetrics::fromVar (const juce::var& v)
{
    SoundMetrics m;
    m.peakDb = v["peakDb"];
    m.centroidHz = v["centroidHz"];
    m.tailSeconds = v["tailSeconds"];
    m.sampleRate = v["sampleRate"];
    m.runs = v.hasProperty ("runs") ? static_cast<int> (v["runs"]) : 1;
    if (auto* env = v["envelopeDb"].getArray())
        for (auto& d : *env)
            m.envelopeDb.push_back (static_cast<double> (d));
    return m;
}

Comparison compare (const SoundMetrics& a, const SoundMetrics& ref, double envTol, double centroidTol, double tailTol)
{
    Comparison c;
    double loudest = floorDb;
    for (auto d : ref.envelopeDb)
        loudest = std::max (loudest, d);
    const size_t n = std::min (a.envelopeDb.size(), ref.envelopeDb.size());
    int counted = 0, within = 0;
    double ea = 0, er = 0;
    for (size_t k = 0; k < n; ++k)
    {
        ea += std::pow (10.0, a.envelopeDb[k] / 10);
        er += std::pow (10.0, ref.envelopeDb[k] / 10);
        if (ref.envelopeDb[k] < loudest - 40)
            continue;
        const double diff = std::abs (a.envelopeDb[k] - ref.envelopeDb[k]);
        ++counted;
        within += diff <= envTol ? 1 : 0;
        if (diff > c.worstEnvelopeDb)
        {
            c.worstEnvelopeDb = diff;
            c.worstWindow = static_cast<int> (k);
        }
    }
    c.windowsWithin = counted > 0 ? static_cast<double> (within) / counted : 1.0;
    c.energyDiffDb = er > 0 && ea > 0 ? 10 * std::log10 (ea / er) : 0.0;
    c.centroidError = ref.centroidHz > 0 ? std::abs (a.centroidHz - ref.centroidHz) / ref.centroidHz : 0;
    c.tailError = ref.tailSeconds > 0 ? std::abs (a.tailSeconds - ref.tailSeconds) / ref.tailSeconds : 0;
    c.ok = c.worstEnvelopeDb <= envTol && c.centroidError <= centroidTol && c.tailError <= tailTol;
    return c;
}

juce::String Comparison::summary() const
{
    return juce::String (ok ? "OK  " : "FAIL") + "  loudness " + juce::String (worstEnvelopeDb, 2) + " dB (window " + juce::String (worstWindow)
         + ")  centroid " + juce::String (centroidError * 100, 1) + "%  tail " + juce::String (tailError * 100, 1) + "%  energy "
         + juce::String (energyDiffDb, 2) + " dB  windows within " + juce::String (windowsWithin * 100, 1) + "%";
}
} // namespace bb::io
