#include "sampler/SamplerTools.h"

#include "dsp/PitchTrack.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerVoice.h"

#include <cmath>

namespace bb::sampler
{
namespace
{
double dbLin (double d) { return std::pow (10.0, d / 20); }
double num (const juce::var& o, const char* k, double def)
{
    const auto v = js::get (o, k);
    return js::isNullish (v) ? def : js::toNumber (v);
}
const std::vector<float>& ch0 (const Sample& v, size_t c = 0) { return v.channels[c]->channels[0]; }
} // namespace

std::shared_ptr<const Sample> viewOf (const juce::var& m, SampleStore& store)
{
    return store.find (js::get (m, "sid").toString(), js::truthy (js::get (m, "rev")));
}

double zeroCrossing (const Sample& v, double frac, double ms)
{
    const auto& x = ch0 (v);
    const long n = v.length, i0 = std::lround (frac * n), w = std::lround (v.sampleRate * ms / 1000);
    if (i0 <= 0 || i0 >= n)
        return frac;
    for (long d = 0; d <= w; ++d)
        for (long i : { i0 - d, i0 + d })
            if (i > 0 && i < n && (x[static_cast<size_t> (i - 1)] <= 0) != (x[static_cast<size_t> (i)] <= 0))
                return static_cast<double> (i) / n;
    return frac;
}

std::optional<std::pair<double, double>> soundBounds (const Sample& v, double db)
{
    if (v.peak <= 0)
        return std::nullopt;
    const double th = v.peak * dbLin (db);
    const auto loud = [&] (int i)
    {
        for (auto& c : v.channels)
            if (std::abs (c->channels[0][static_cast<size_t> (i)]) > th)
                return true;
        return false;
    };
    int a = 0, b = v.length - 1;
    while (a < v.length && ! loud (a))
        ++a;
    while (b > a && ! loud (b))
        --b;
    if (a >= b)
        return std::nullopt;
    return std::make_pair (std::max (0.0, (a - v.sampleRate * .002) / v.length), std::min (1.0, (b + v.sampleRate * .015) / v.length));
}

std::optional<Root> detectRoot (const Sample& v, double s, double e)
{
    const int i0 = static_cast<int> (std::floor (s * v.length));
    const int i1 = std::min (static_cast<int> (std::ceil (e * v.length)), i0 + static_cast<int> (std::lround (v.sampleRate * 6)));
    std::vector<float> x (static_cast<size_t> (std::max (0, i1 - i0)), 0.0f);
    for (auto& c : v.channels)
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += c->channels[0][static_cast<size_t> (i0) + i] / static_cast<float> (v.channels.size());
    if (x.size() < v.sampleRate * .05)
        return std::nullopt;
    const auto an = dsp::analyzePitch (x, v.sampleRate);
    std::vector<std::pair<double, double>> pts;
    for (size_t f = 0; f < an.f0.size(); ++f)
        if (an.f0[f] > 0)
            pts.emplace_back (dsp::hzToMidi (an.f0[f]), an.rms[f]);
    if (pts.size() < 4)
        return std::nullopt;
    // the loudest-weighted median, so a pitch the sound settles on wins over a quick slide into it
    std::sort (pts.begin(), pts.end());
    double tot = 0, acc = 0, med = pts[0].first;
    for (auto& p : pts)
        tot += p.second;
    for (auto& p : pts)
    {
        acc += p.second;
        if (acc >= tot / 2)
        {
            med = p.first;
            break;
        }
    }
    double ws = 0, w = 0;
    for (auto& p : pts)
        if (std::abs (p.first - med) < .5)
        {
            ws += p.first * p.second;
            w += p.second;
        }
    const double mid = w > 0 ? ws / w : med;
    Root r;
    r.root = static_cast<int> (std::lround (mid));
    r.fine = static_cast<int> (std::lround ((r.root - mid) * 100));
    r.conf = std::min (1.0, static_cast<double> (pts.size()) / std::max<size_t> (1, an.f0.size()) * 1.5);
    return r;
}

std::vector<double> onsets (const Sample& v, double s, double e, double sens)
{
    const int i0 = static_cast<int> (std::floor (s * v.length)), i1 = static_cast<int> (std::ceil (e * v.length));
    const int hop = std::max (32, static_cast<int> (std::lround (v.sampleRate * .005))), nF = (i1 - i0) / hop;
    if (nF < 8)
        return {};
    std::vector<double> en (static_cast<size_t> (nF));
    for (int f = 0; f < nF; ++f)
    {
        double sum = 0;
        for (auto& c : v.channels)
        {
            const auto& x = c->channels[0];
            for (int i = i0 + f * hop, j = i + hop; i < j; ++i)
            {
                const double h = x[static_cast<size_t> (i)] - (i > 0 ? x[static_cast<size_t> (i - 1)] : 0.0f);
                sum += h * h + x[static_cast<size_t> (i)] * x[static_cast<size_t> (i)] * .15;
            }
        }
        en[static_cast<size_t> (f)] = std::sqrt (sum / hop);
    }
    double mx = 0;
    for (auto q : en)
        mx = std::max (mx, q);
    if (mx <= 0)
        return {};
    const double floor = mx * dbLin (-38 + sens * 10), ratio = 1.35 + (1 - sens) * 3.2;
    const int gap = static_cast<int> (std::lround (.06 * v.sampleRate / hop));
    std::vector<double> out;
    int last = -gap;
    for (int f = 3; f < nF - 1; ++f)
    {
        const auto E = [&en] (int k) { return en[static_cast<size_t> (k)]; };
        const double before = std::max ({ E (f - 1), E (f - 2), E (f - 3), 1e-6 }), rise = std::max (E (f), E (f + 1)) / before;
        if (E (f) > floor && rise > ratio && f - last >= gap)
        {
            // back up to where the hit begins: the quietest point just before it
            int b = f;
            double lo = E (f);
            for (int g = f - 1; g >= std::max (0, f - 3); --g)
                if (E (g) < lo)
                {
                    lo = E (g);
                    b = g;
                }
            const double pos = static_cast<double> (i0 + b * hop) / v.length;
            if (pos > s + .002 && pos < e - .002)
                out.push_back (zeroCrossing (v, pos, 2));
            last = f;
        }
    }
    return out;
}

std::vector<double> autoSlice (juce::var& m, double bpm, SampleStore& store)
{
    auto sl = js::get (m, "sl");
    auto e = store.find (js::get (m, "sid").toString(), js::truthy (js::get (m, "rev")));
    if (e == nullptr)
        return {};
    const double s = num (m, "s", 0), en = num (m, "e", 1), dur0 = e->seconds(), reg0 = (en - s) * dur0;
    std::vector<double> pts;
    const auto by = js::get (sl, "by").toString();
    if (by == "trans")
        pts = onsets (*e, s, en, num (sl, "sens", .5));
    else if (by == "beats")
    {
        const double beats = fitBeats (m, reg0, bpm), beat = 60 / (bpm > 0 ? bpm : 120), per = beats > 0 ? reg0 / beats : beat;
        const double step = per / (num (sl, "div", 4) > 0 ? num (sl, "div", 4) : 4) / dur0;
        for (double x = s + step; x < en - step * .25 && pts.size() < 127; x += step)
            pts.push_back (x);
    }
    else
    {
        const int n = std::clamp (static_cast<int> (std::lround (num (sl, "n", 8))), 2, 64);
        for (int i = 1; i < n; ++i)
            pts.push_back (s + (en - s) * i / n);
    }
    if (pts.size() > 127)
        pts.resize (127);
    juce::Array<juce::var> a;
    for (auto& x : pts)
        a.add (std::round (x * 1e6) / 1e6);
    js::set (sl, "pts", a);
    return pts;
}

juce::String sampleColour (const juce::String& name)
{
    static const char* c[] = { "#f2b84b", "#f08a5d", "#e7cf73", "#9fd36b", "#6fc7d9", "#8fa2ff", "#c58df0", "#f28fb7" };
    uint32_t h = 0;
    for (auto p = name.getCharPointer(); ! p.isEmpty(); ++p)
        h = h * 31 + static_cast<uint32_t> (*p);
    return c[h % 8];
}

void setSample (juce::var& ch, const juce::String& sid, const juce::String& name, bool keep, std::optional<int> root, bool colour, double bpm, SampleStore& store)
{
    const auto old = js::get (ch, "smp");
    const bool keeping = keep && js::truthy (old);
    const auto oldName = js::get (old, "name").toString(), chName = js::get (ch, "name").toString();
    const bool autoName = chName.isEmpty() || chName == oldName || chName == "Sampler"
                       || (chName.startsWith ("Sampler ") && chName.substring (8).containsOnly ("0123456789") && chName.length() > 8);
    js::set (ch, "type", "sampler");
    juce::var m;
    if (keeping)
    {
        m = js::deepCopy (old);
        js::set (m, "sid", sid);
        js::set (m, "name", name);
        for (auto [k, v] : { std::pair<const char*, double> { "s", 0 }, { "e", 1 }, { "la", 0 }, { "lb", 1 }, { "fi", 0 }, { "fo", 0 } })
            js::set (m, k, v);
        auto sl = js::get (m, "sl");
        js::set (sl, "pts", juce::Array<juce::var>());
        js::set (sl, "man", false);
        if (root)
        {
            js::set (m, "root", *root);
            js::set (m, "fine", 0);
        }
    }
    else
    {
        m = js::object();
        js::set (m, "sid", sid);
        js::set (m, "name", name);
        js::set (m, "root", root.value_or (60));
        js::set (m, "cut", false);
    }
    m = model::smpFill (m);
    js::set (ch, "smp", m);
    if (keeping && js::truthy (js::get (js::get (m, "sl"), "on")))
        autoSlice (m, bpm, store);
    if (autoName)
        js::set (ch, "name", name.substring (0, 40));
    if (colour)
        js::set (ch, "color", sampleColour (name));
}

int slicePattern (juce::var& S, const juce::var& ch, SampleStore& store)
{
    const auto m = js::get (ch, "smp");
    auto e = store.find (js::get (m, "sid").toString(), js::truthy (js::get (m, "rev")));
    if (e == nullptr || ! js::truthy (js::get (js::get (m, "sl"), "on")))
        return 0;
    const double bpm = num (S, "bpm", 120), s = num (m, "s", 0), en = num (m, "e", 1), dur0 = e->seconds(), reg0 = (en - s) * dur0;
    const double beats = fitBeats (m, reg0, bpm), sd = model::stepSec (S);
    const double scale = beats > 0 ? beats * 60 / bpm / reg0 : 1; // output seconds per second of the original
    std::vector<double> cuts { s };
    if (auto* pts = js::get (js::get (m, "sl"), "pts").getArray())
        for (auto& x : *pts)
            cuts.push_back (js::toNumber (x));
    cuts.push_back (en);
    const int root = static_cast<int> (num (m, "root", 60));
    juce::Array<juce::var> notes;
    double lastS = 0;
    for (size_t i = 0; i + 1 < cuts.size(); ++i)
    {
        const double st = (cuts[i] - s) * dur0 * scale / sd, l = (cuts[i + 1] - cuts[i]) * dur0 * scale / sd;
        if (st >= 64)
            break;
        auto* n = new juce::DynamicObject();
        n->setProperty ("p", root + static_cast<int> (i));
        n->setProperty ("s", std::round (st * 100) / 100);
        n->setProperty ("l", std::max (.25, std::round (l * 100) / 100));
        n->setProperty ("v", .8);
        notes.add (juce::var (n));
        lastS = std::round (st * 100) / 100;
    }
    if (notes.isEmpty())
        return 0;
    auto p = model::curPat (S);
    const double end = lastS + 1, len = end <= 16 ? 16 : end <= 32 ? 32 : 64;
    if (num (p, "len", 16) < len)
    {
        js::set (p, "len", len);
        if (auto* data = js::get (p, "data").getDynamicObject())
            for (auto& prop : data->getProperties())
                model::cell (p, prop.name.toString());
    }
    auto c = model::cell (p, js::get (ch, "id").toString());
    if (auto* steps = js::get (c, "steps").getArray())
        for (int i = 0; i < steps->size(); ++i)
            steps->set (i, 0);
    js::set (c, "notes", notes);
    return notes.size();
}
} // namespace bb::sampler
