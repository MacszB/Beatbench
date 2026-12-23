#include "sampler/SamplerTools.h"

#include "dsp/PitchTrack.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "sampler/SamplerVoice.h"
#include "sampler/Stretch.h"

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
    // a slice with a pitch of its own keeps it: each new slice sounds like the old one its middle was in
    if (const auto* was = js::get (sl, "pitch").getArray(); was != nullptr && ! was->isEmpty())
    {
        const auto old = js::get (sl, "pts");
        juce::Array<juce::var> pitch;
        for (size_t i = 0; i <= pts.size(); ++i)
        {
            const double mid = ((i == 0 ? s : pts[i - 1]) + (i == pts.size() ? en : pts[i])) / 2;
            int k = 0;
            for (int j = 0; j < old.size(); ++j)
                k += js::toNumber (old[j]) <= mid ? 1 : 0;
            pitch.add (k < was->size() ? (*was)[k] : juce::var (0.0));
        }
        js::set (sl, "pitch", pitch);
    }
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
        js::set (sl, "pitch", juce::Array<juce::var>());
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

double slicePitch (const juce::var& smp, int i)
{
    const auto p = js::get (js::get (smp, "sl"), "pitch");
    return i >= 0 && i < p.size() ? js::toNumber (p[i]) : 0;
}

void setSlicePitch (juce::var& smp, int i, double semitones)
{
    auto sl = js::get (smp, "sl");
    juce::Array<juce::var> p;
    for (int k = 0; k <= js::get (sl, "pts").size(); ++k)
        p.add (k == i ? std::clamp (semitones, -24.0, 24.0) : slicePitch (smp, k));
    js::set (sl, "pitch", p);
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

EditAudio renderEdit (const juce::var& ch, double bpm, std::optional<int> slice, SampleStore& store)
{
    const auto m = js::get (ch, "smp");
    const auto e = viewOf (m, store);
    if (e == nullptr)
        return {};
    // the real stretch, not its stand-in: asked for here, then waited for
    if (! smpPlay (ch, bpm, store))
        return {};
    StretchCache::shared().waitForAll();
    NoteOptions o;
    o.print = true;
    constexpr int lead = 2 * dsp::quantum;
    const double sr = e->sampleRate;
    const auto pitch = slice ? std::optional<double> (num (m, "root", 60) + *slice) : std::nullopt;
    auto n = makeNote (ch, lead / sr, pitch, 1, .9, 0, .6, 0, sr, bpm, o, store); // (velocity .9: the sound's own level)
    if (! n)
        return {};
    EditAudio out;
    out.sampleRate = sr;
    out.a = n->a;
    out.b = n->b;
    out.la = n->la;
    out.lb = n->lb;
    out.rate = n->rate;
    const auto len = static_cast<size_t> (std::max (1L, std::lround ((n->b - n->a) / n->rate * sr)));
    for (auto& g : n->graphs)
    {
        std::vector<float> y (lead + len, 0.0f);
        for (size_t i = 0; i < y.size(); i += dsp::quantum)
            g->process (y.data() + i, static_cast<int> (std::min<size_t> (dsp::quantum, y.size() - i)));
        y.erase (y.begin(), y.begin() + lead);
        for (auto v : y)
            out.peak = std::max (out.peak, std::abs (v));
        out.channels.push_back (std::move (y));
    }
    return out;
}

std::optional<SavedEdit> saveEdit (const juce::var& ch, double bpm, const juce::String& name, SampleStore& store)
{
    auto y = renderEdit (ch, bpm, {}, store);
    if (y.channels.empty())
        return std::nullopt;
    // louder than a file can hold: kept just under full, and the rest is the new channel's Volume
    double gain = 0;
    if (y.peak > .999f)
    {
        const float k = .999f / y.peak;
        for (auto& c : y.channels)
            for (auto& v : c)
                v *= k;
        gain = std::min (24.0, -20 * std::log10 (static_cast<double> (k)));
    }
    SavedEdit r;
    r.seconds = static_cast<double> (y.channels[0].size()) / y.sampleRate;
    r.channels = static_cast<int> (y.channels.size());
    r.sid = store.store (y.channels, y.sampleRate, name);
    if (r.sid.isEmpty())
        return std::nullopt;
    const auto old = model::smpFill (js::get (ch, "smp"));
    auto m = js::deepCopy (old);
    const auto part = [&y] (double seconds) { return std::clamp ((seconds - y.a) / std::max (1e-6, y.b - y.a), 0.0, 1.0); };
    const bool sliced = js::truthy (js::get (js::get (m, "sl"), "on")), loop = js::truthy (js::get (m, "loop")) && ! sliced;
    const double s = num (old, "s", 0), en = num (old, "e", 1), bufferSeconds = en > s ? (y.b - y.a) / (en - s) : 1;
    js::set (m, "sid", r.sid);
    js::set (m, "name", name);
    js::set (m, "s", 0.0);
    js::set (m, "e", 1.0);
    js::set (m, "la", loop ? part (y.la) : 0.0);
    js::set (m, "lb", loop ? part (y.lb) : 1.0);
    if (loop)
        js::set (m, "xf", 0.0); // (it is in the sound)
    js::set (m, "fi", 0.0);
    // (a loop has no fade at its end; it is kept for when looping is turned off)
    js::set (m, "fo", loop ? num (old, "fo", 0) * bufferSeconds / std::max (1e-6, viewOf (old, store)->seconds()) / y.rate : 0.0);
    js::set (m, "rev", false);
    js::set (m, "norm", false);
    js::set (m, "gain", gain);
    js::set (m, "fine", 0.0);
    js::set (m, "flt", js::deepCopy (js::get (model::smpFill (juce::var()), "flt")));
    // still fitted to as many beats, so it follows the tempo from here on
    const double beats = fitBeats (old, (en - s) * viewOf (old, store)->seconds(), bpm), want = beats * 60 / (bpm > 0 ? bpm : 120);
    js::set (js::get (m, "fit"), "beats", beats > 0 && std::abs (want / r.seconds - 1) < 1e-3 ? beats : 0.0);
    juce::Array<juce::var> pts;
    if (auto* p = js::get (js::get (old, "sl"), "pts").getArray())
        for (auto& x : *p)
            pts.add (part (js::toNumber (x) * bufferSeconds));
    js::set (js::get (m, "sl"), "pts", pts);
    r.smp = model::smpFill (m);
    return r;
}
} // namespace bb::sampler
