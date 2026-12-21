#include "dsp/VocalDsp.h"

#include <cmath>
#include <map>

namespace bb::dsp::vdsp
{
namespace
{
constexpr double pi = juce::MathConstants<double>::pi;
std::vector<double> sineWin (int n)
{
    std::vector<double> w (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        w[static_cast<size_t> (i)] = std::sin (pi * (i + .5) / n);
    return w;
}
double goertzel (const std::vector<float>& x, size_t a, int n, double f, double sr, const std::vector<double>& w)
{
    const double k = 2 * std::cos (2 * pi * f / sr);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i)
    {
        const double s = x[a + static_cast<size_t> (i)] * w[static_cast<size_t> (i)] + k * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return s1 * s1 + s2 * s2 - k * s1 * s2;
}
} // namespace

void fft (std::vector<double>& re, std::vector<double>& im, bool inv)
{
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const size_t half = len >> 1, step = n / len;
        for (size_t i = 0; i < n; i += len)
            for (size_t j = 0; j < half; ++j)
            {
                const double ang = 2 * pi * static_cast<double> (j * step) / static_cast<double> (n);
                const double wr = std::cos (ang), wi = inv ? std::sin (ang) : -std::sin (ang);
                const size_t a = i + j, b = a + half;
                const double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr;
                im[b] = im[a] - xi;
                re[a] += xr;
                im[a] += xi;
            }
    }
    if (inv)
        for (size_t i = 0; i < n; ++i)
        {
            re[i] /= static_cast<double> (n);
            im[i] /= static_cast<double> (n);
        }
}

std::vector<float> stft (const std::vector<float>& x, int n, int hop, const std::function<void (std::vector<double>&, std::vector<double>&, int)>& fn)
{
    const long N = static_cast<long> (x.size());
    const auto w = sineWin (n);
    const int H = n >> 1;
    std::vector<float> y (x.size(), 0.0f), ws (x.size(), 0.0f);
    std::vector<double> re (static_cast<size_t> (n)), im (static_cast<size_t> (n));
    int f = 0;
    for (long s = -n + hop; s < N; s += hop, ++f)
    {
        for (int i = 0; i < n; ++i)
        {
            const long j = s + i;
            re[static_cast<size_t> (i)] = j >= 0 && j < N ? x[static_cast<size_t> (j)] * w[static_cast<size_t> (i)] : 0;
            im[static_cast<size_t> (i)] = 0;
        }
        fft (re, im, false);
        fn (re, im, f);
        im[0] = 0;
        im[static_cast<size_t> (H)] = 0;
        for (int k = 1; k < H; ++k)
        {
            re[static_cast<size_t> (n - k)] = re[static_cast<size_t> (k)];
            im[static_cast<size_t> (n - k)] = -im[static_cast<size_t> (k)];
        }
        fft (re, im, true);
        for (int i = 0; i < n; ++i)
        {
            const long j = s + i;
            if (j >= 0 && j < N)
            {
                y[static_cast<size_t> (j)] += static_cast<float> (re[static_cast<size_t> (i)] * w[static_cast<size_t> (i)]);
                ws[static_cast<size_t> (j)] += static_cast<float> (w[static_cast<size_t> (i)] * w[static_cast<size_t> (i)]);
            }
        }
    }
    for (size_t i = 0; i < y.size(); ++i)
        y[i] = ws[i] > 1e-3f ? y[i] / ws[i] : 0.0f;
    return y;
}

std::array<double, 5> biq (const juce::String& type, double f, double Q, double sr)
{
    const double w = 2 * pi * std::min (f, sr * .45) / sr, cw = std::cos (w), a = std::sin (w) / (2 * Q);
    double b0, b1, b2;
    const double a0 = 1 + a, a1 = -2 * cw, a2 = 1 - a;
    if (type == "hp")
    {
        b0 = (1 + cw) / 2;
        b1 = -(1 + cw);
        b2 = b0;
    }
    else if (type == "notch")
    {
        b0 = 1;
        b1 = -2 * cw;
        b2 = 1;
    }
    else
    {
        b0 = (1 - cw) / 2;
        b1 = 1 - cw;
        b2 = b0;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

void filtfilt (std::vector<float>& x, const std::vector<std::array<double, 5>>& cs)
{
    const auto run = [&x] (const std::array<double, 5>& c)
    {
        double z1 = 0, z2 = 0;
        for (auto& s : x)
        {
            const double v = s, y = c[0] * v + z1;
            z1 = c[1] * v - c[3] * y + z2;
            z2 = c[2] * v - c[4] * y;
            s = static_cast<float> (y);
        }
    };
    for (auto& c : cs)
        run (c);
    std::reverse (x.begin(), x.end());
    for (auto& c : cs)
        run (c);
    std::reverse (x.begin(), x.end());
}

std::optional<Hum> findHum (const std::vector<float>& x, double sr, const std::vector<float>* pre)
{
    const int n = static_cast<int> (std::lround (sr * .3));
    std::vector<double> w (static_cast<size_t> (n));
    for (int i = 0; i < n; ++i)
        w[static_cast<size_t> (i)] = .5 - .5 * std::cos (2 * pi * i / n);
    std::vector<std::pair<const std::vector<float>*, size_t>> blocks;
    const auto en = [n] (const std::vector<float>& s, size_t a)
    {
        double e = 0;
        for (size_t i = a; i < a + static_cast<size_t> (n); i += 4)
            e += s[i] * s[i];
        return e;
    };
    if (pre != nullptr && pre->size() >= static_cast<size_t> (n))
        for (size_t a = 0; a + static_cast<size_t> (n) <= pre->size() && blocks.size() < 5; a += static_cast<size_t> (n))
            blocks.emplace_back (pre, a);
    if (blocks.size() < 2 && x.size() >= static_cast<size_t> (n) * 2)
    {
        std::vector<std::pair<double, size_t>> cand;
        for (size_t a = 0; a + static_cast<size_t> (n) <= x.size(); a += static_cast<size_t> (std::lround (n / 3.0)))
            cand.emplace_back (en (x, a), a);
        auto sorted = cand;
        std::stable_sort (sorted.begin(), sorted.end(), [] (auto& p, auto& q) { return p.first < q.first; });
        const double loud = sorted[static_cast<size_t> (std::floor (sorted.size() * .8))].first;
        for (auto& [e, a] : sorted)
        {
            if (blocks.size() >= 5 || e > loud * .01)
                break;
            bool apart = true;
            for (auto& [s, b] : blocks)
                apart = apart && (s != &x || std::abs (static_cast<long> (b) - static_cast<long> (a)) >= n);
            if (apart)
                blocks.emplace_back (&x, a);
        }
    }
    if (blocks.empty())
        return std::nullopt;
    struct Score { double base, v; std::vector<int> hs; };
    const auto score = [&] (double base)
    {
        std::vector<std::pair<int, double>> med;
        for (int h = 1; h <= 8 && base * h < sr / 2 - 50; ++h)
        {
            const double f = base * h;
            std::vector<double> r;
            for (auto& [s, a] : blocks)
            {
                double nb = 0;
                for (int d : { -15, -11, 11, 15 })
                    nb += goertzel (*s, a, n, f + d, sr, w) / 4;
                r.push_back (10 * std::log10 ((goertzel (*s, a, n, f, sr, w) + 1e-20) / (nb + 1e-20)));
            }
            std::sort (r.begin(), r.end());
            med.emplace_back (h, r[r.size() >> 1]);
        }
        Score sc { base, 0, {} };
        std::vector<double> top;
        for (auto& [h, v] : med)
        {
            if (v > 6)
                sc.hs.push_back (h);
            top.push_back (v);
        }
        std::sort (top.begin(), top.end(), std::greater<>());
        if (sc.hs.size() >= 2 && top.size() >= 3)
            sc.v = (top[0] + top[1] + top[2]) / 3;
        return sc;
    };
    const auto a = score (50), b = score (60);
    const auto& best = a.v > b.v ? a : b;
    const auto& other = a.v > b.v ? b : a;
    if (best.v > 8 && best.v > other.v + 3)
        return Hum { best.base, best.hs };
    return std::nullopt;
}

std::optional<NoiseProfile> noiseProfile (const std::vector<float>& x, double sr, const std::vector<float>* pre)
{
    const int n = sr > 32000 ? 2048 : 1024, hop = n >> 1, H = n >> 1;
    const auto w = sineWin (n);
    double W2 = 0;
    for (auto v : w)
        W2 += v * v;
    struct Fr { const std::vector<float>* s; size_t a; double e; };
    const auto frames = [&] (const std::vector<float>* s)
    {
        std::vector<Fr> out;
        if (s == nullptr)
            return out;
        for (size_t a = 0; a + static_cast<size_t> (n) <= s->size(); a += static_cast<size_t> (hop))
        {
            double e = 0;
            for (int i = 0; i < n; ++i)
            {
                const double v = (*s)[a + static_cast<size_t> (i)] * w[static_cast<size_t> (i)];
                e += v * v;
            }
            out.push_back ({ s, a, e });
        }
        return out;
    };
    const auto fx = frames (&x);
    if (fx.size() < 2)
        return std::nullopt;
    const auto fp = pre != nullptr && pre->size() >= static_cast<size_t> (n) * 2 ? frames (pre) : std::vector<Fr>();
    const auto mean = [] (const std::vector<Fr>& a) { double s = 0; for (auto& f : a) s += f.e; return s / std::max<size_t> (1, a.size()); };
    auto byE = fx;
    std::stable_sort (byE.begin(), byE.end(), [] (auto& p, auto& q) { return p.e < q.e; });
    double loud = byE[static_cast<size_t> (std::floor (byE.size() * .85))].e;
    if (loud == 0)
        loud = 1e-20;
    const std::vector<Fr> quiet (byE.begin(), byE.begin() + static_cast<long> (std::max<size_t> (3, static_cast<size_t> (std::floor (byE.size() * .1)))));
    const double qE = mean (quiet);
    auto pq = fp;
    std::stable_sort (pq.begin(), pq.end(), [] (auto& p, auto& q) { return p.e < q.e; });
    pq.resize (std::min (pq.size(), std::max<size_t> (2, fp.size() >> 1)));
    const double pE = mean (pq);
    const auto spec = [&] (const Fr& f, std::vector<double>& out)
    {
        std::vector<double> re (static_cast<size_t> (n)), im (static_cast<size_t> (n), 0.0);
        for (int i = 0; i < n; ++i)
            re[static_cast<size_t> (i)] = (*f.s)[f.a + static_cast<size_t> (i)] * w[static_cast<size_t> (i)];
        fft (re, im, false);
        out.resize (static_cast<size_t> (H + 1));
        for (int k = 0; k <= H; ++k)
            out[static_cast<size_t> (k)] = re[static_cast<size_t> (k)] * re[static_cast<size_t> (k)] + im[static_cast<size_t> (k)] * im[static_cast<size_t> (k)];
    };
    NoiseProfile P;
    P.n = n;
    const std::vector<Fr>* pick = nullptr;
    if (pq.size() >= 2 && pE <= std::max (qE * 4, loud * 1e-4))
    {
        pick = &pq;
        P.src = "count-in";
    }
    else if (qE < loud * .03)
    {
        pick = &quiet;
        P.src = "pauses";
    }
    std::vector<double> psd (static_cast<size_t> (H + 1), 0.0), tmp;
    if (pick != nullptr)
        for (auto& f : *pick)
        {
            spec (f, tmp);
            for (int k = 0; k <= H; ++k)
                psd[static_cast<size_t> (k)] += tmp[static_cast<size_t> (k)] / static_cast<double> (pick->size());
        }
    else
    {
        // no pauses: the 20th percentile of each band (scaled up), then a running median across bands
        P.src = "estimate";
        P.conf = .5;
        const size_t step = std::max<size_t> (1, fx.size() / 240);
        std::vector<std::vector<double>> cols;
        for (size_t i = 0; i < fx.size(); i += step)
        {
            cols.emplace_back();
            spec (fx[i], cols.back());
        }
        std::vector<double> col (cols.size()), p20 (static_cast<size_t> (H + 1));
        for (int k = 0; k <= H; ++k)
        {
            for (size_t j = 0; j < cols.size(); ++j)
                col[j] = cols[j][static_cast<size_t> (k)];
            std::sort (col.begin(), col.end());
            p20[static_cast<size_t> (k)] = col[static_cast<size_t> (std::floor (cols.size() * .2))] * 4.5;
        }
        for (int k = 0; k <= H; ++k)
        {
            std::vector<double> win;
            for (int j = std::max (0, k - 8); j <= std::min (H, k + 8); ++j)
                win.push_back (p20[static_cast<size_t> (j)]);
            std::sort (win.begin(), win.end());
            psd[static_cast<size_t> (k)] = win[win.size() >> 1];
        }
    }
    auto sm = psd;
    for (int k = 1; k < H; ++k)
        sm[static_cast<size_t> (k)] = (psd[static_cast<size_t> (k - 1)] + 2 * psd[static_cast<size_t> (k)] + psd[static_cast<size_t> (k + 1)]) / 4;
    double e = 0;
    if (pick != nullptr)
        e = mean (*pick);
    else
    {
        for (auto v : sm)
            e += v;
        e /= n;
    }
    P.psd = sm;
    P.db = std::max (-120.0, 10 * std::log10 (e / W2 + 1e-14));
    return P;
}

std::vector<float> denoise (const std::vector<float>& x, double sr, const NoiseProfile& prof, const CleanOptions& o)
{
    const int n = prof.n, hop = n >> 2, H = n >> 1;
    const double amt = o.amt, gate = o.gate;
    const double floor = std::pow (10.0, -amt * 30 * prof.conf / 20), mul = std::pow (10.0, (-3 + 12 * o.sens) / 10);
    std::vector<double> Nk (static_cast<size_t> (H + 1)), G (static_cast<size_t> (H + 1), 1.0), gam (static_cast<size_t> (H + 1), 1.0), Gs (static_cast<size_t> (H + 1), 1.0),
        g1 (static_cast<size_t> (H + 1));
    double NT = 0;
    for (int k = 0; k <= H; ++k)
    {
        Nk[static_cast<size_t> (k)] = std::max (prof.psd[static_cast<size_t> (k)] * mul, 1e-14);
        if (k >= 2)
            NT += Nk[static_cast<size_t> (k)];
    }
    const double gthr = std::pow (10.0, (4 + 8 * gate) / 10), gdepth = std::pow (10.0, -gate * 40 / 20);
    const int holdF = static_cast<int> (std::ceil (.18 * sr / hop));
    int hold = 0;
    double gg = 1;
    return stft (x, n, hop, [&] (std::vector<double>& re, std::vector<double>& im, int)
    {
        double PT = 0;
        for (int k = 0; k <= H; ++k)
        {
            const auto K = static_cast<size_t> (k);
            const double P = re[K] * re[K] + im[K] * im[K], gm = P / Nk[K], xi = .96 * G[K] * G[K] * gam[K] + .04 * std::max (gm - 1, 0.0);
            double g = xi / (1 + xi);
            if (g < floor)
                g = floor;
            G[K] = g;
            gam[K] = std::min (gm, 1e6);
            if (k >= 2)
                PT += P;
        }
        for (int k = 0; k <= H; ++k)
            g1[static_cast<size_t> (k)] = .25 * G[static_cast<size_t> (std::max (0, k - 1))] + .5 * G[static_cast<size_t> (k)] + .25 * G[static_cast<size_t> (std::min (H, k + 1))];
        for (int k = 0; k <= H; ++k)
        {
            const auto K = static_cast<size_t> (k);
            Gs[K] = g1[K] > Gs[K] ? g1[K] : Gs[K] + (g1[K] - Gs[K]) * .55;
        }
        if (gate > 0)
        {
            if (PT > NT * gthr)
                hold = holdF;
            else if (hold > 0)
                --hold;
            const double tg = hold > 0 ? 1 : gdepth;
            gg += (tg - gg) * (tg > gg ? .85 : .3);
        }
        for (int k = 0; k <= H; ++k)
        {
            const auto K = static_cast<size_t> (k);
            const double g = Gs[K] * gg;
            re[K] *= g;
            im[K] *= g;
        }
    });
}

std::vector<float> clean (const std::vector<float>& x, double sr, const std::vector<float>* pre0, const CleanOptions& o, CleanInfo& info)
{
    auto y = x;
    std::vector<float> p;
    const bool hasPre = pre0 != nullptr && pre0->size() > sr * .1;
    if (hasPre)
        p = *pre0;
    for (auto* s : { &y, &p })
    {
        if (s->empty())
            continue;
        double m = 0;
        for (auto v : *s)
            m += v;
        m /= static_cast<double> (s->size());
        if (std::abs (m) > 1e-6)
            for (auto& v : *s)
                v = static_cast<float> (v - m);
    }
    std::optional<Hum> found;
    if (o.hum == "auto")
        found = findHum (y, sr, hasPre ? &p : nullptr);
    else if (o.hum.getDoubleValue() > 0)
        found = Hum { o.hum.getDoubleValue(), { 1, 2, 3, 4, 5, 6, 7, 8 } };
    const double hum = found ? found->base : 0;
    std::vector<std::array<double, 5>> cs;
    if (o.low > 0)
        cs.push_back (biq ("hp", o.low, std::sqrt (.5), sr));
    if (found)
        for (int h : found->hs)
            if (h * hum < sr / 2 - 100)
                cs.push_back (biq ("notch", h * hum, h * hum / 4, sr));
    if (! cs.empty())
    {
        filtfilt (y, cs);
        if (hasPre)
            filtfilt (p, cs);
    }
    const auto prof = noiseProfile (y, sr, hasPre ? &p : nullptr);
    info.db = prof ? std::round (prof->db) : -120;
    info.src = prof ? prof->src : juce::String ("none");
    info.hum = hum;
    if (! prof || ! (o.amt > 0 || o.gate > 0) || prof->db < -96)
        return y;
    return denoise (y, sr, *prof, o);
}

Curve shiftCurve (const std::vector<float>& f0, double hop, const Tune& tune, const std::array<bool, 12>& mask, const ShiftFx& fx, const std::vector<Edit>& edits)
{
    const int n = static_cast<int> (f0.size());
    const double NaN = std::numeric_limits<double>::quiet_NaN();
    Curve C;
    C.shift.assign (static_cast<size_t> (n), 0.0f);
    C.target.assign (static_cast<size_t> (n), 0.0f);
    C.note.assign (static_cast<size_t> (n), 0.0f);
    C.center.assign (static_cast<size_t> (n), static_cast<float> (NaN));
    const auto ok = [&mask] (double m) { return mask[static_cast<size_t> (((static_cast<long> (std::lround (m)) % 12) + 12) % 12)]; };
    const auto near = [&] (double x)
    {
        const double r = std::round (x);
        for (int k = 0; k <= 6; ++k)
        {
            if (ok (r + k) && ok (r - k))
                return std::abs (r + k - x) < std::abs (r - k - x) ? r + k : r - k;
            if (ok (r + k))
                return r + k;
            if (ok (r - k))
                return r - k;
        }
        return r;
    };
    const bool tOn = tune.on;
    const double amt = tOn ? tune.amt : 0, nv = tOn ? tune.natvib : 1, flex = tOn ? tune.flex : 0, z = .55 - .45 * flex;
    // the sung pitch, and its centre (a +-90 ms average over the same note's frames)
    std::vector<double> m (static_cast<size_t> (n), NaN), c (static_cast<size_t> (n), NaN);
    for (int i = 0; i < n; ++i)
        if (f0[static_cast<size_t> (i)] > 0)
            m[static_cast<size_t> (i)] = 69 + 12 * std::log2 (f0[static_cast<size_t> (i)] / 440.0);
    for (int i = 0; i < n; ++i)
    {
        if (std::isnan (m[static_cast<size_t> (i)]))
            continue;
        double s = 0;
        int k = 0;
        for (int j = std::max (0, i - 9); j <= std::min (n - 1, i + 9); ++j)
            if (const double v = m[static_cast<size_t> (j)]; ! std::isnan (v) && std::abs (v - m[static_cast<size_t> (i)]) < 1.5)
            {
                s += v;
                ++k;
            }
        c[static_cast<size_t> (i)] = s / k;
    }
    std::vector<double> ed (static_cast<size_t> (n), 0.0);
    for (auto& e : edits)
        for (int i = std::max (0, e.a); i <= std::min (n - 1, e.b); ++i)
            ed[static_cast<size_t> (i)] += e.d;
    // the robot sings one note: the allowed note nearest the middle of the take
    std::vector<double> cs0;
    for (auto v : c)
        if (! std::isnan (v))
            cs0.push_back (v);
    std::sort (cs0.begin(), cs0.end());
    const double robotNote = cs0.empty() ? 60 : near (cs0[cs0.size() >> 1]);
    std::optional<double> prev;
    double stable = 0, cs = 0, vibT = 0, edS = 0;
    bool wasVoiced = false;
    for (int i = 0; i < n; ++i)
    {
        const auto I = static_cast<size_t> (i);
        if (std::isnan (m[I]))
        {
            cs *= .7;
            prev.reset();
            stable = 0;
            wasVoiced = false;
            vibT = 0;
            C.target[I] = static_cast<float> (NaN);
            C.note[I] = static_cast<float> (NaN);
            C.shift[I] = static_cast<float> (fx.pitch + ed[I]);
            continue;
        }
        const double mi = m[I], ci = c[I], d = mi - ci;
        double sh = 0, tg;
        if (tOn)
        {
            tg = near (ci);
            if (prev && ok (*prev) && std::abs (ci - *prev) < .72)
                tg = *prev; // a little stickiness so wobbles don't flip notes
            stable = prev && tg == *prev ? stable + hop : 0;
            prev = tg;
            const double w = flex > 0 ? std::clamp (1 - (std::abs (tg - ci) - z) / .15, 0.0, 1.0) : 1;
            const double tau = std::max (0.0, tune.speed) + tune.human * .3 * std::min (1.0, stable / .25);
            const double corr = (tg - ci) * w, k = tau <= .001 ? 1 : 1 - std::exp (-hop / tau);
            cs = wasVoiced ? cs + (corr - cs) * k : (tau <= .001 ? corr : corr * .35);
            sh = (cs + (nv - 1) * d) * amt;
            C.target[I] = static_cast<float> (tg + ed[I]);
        }
        else
        {
            tg = std::round (ci);
            stable = prev && std::abs (ci - *prev) < .5 ? stable + hop : 0;
            prev = tg;
            C.target[I] = static_cast<float> (NaN);
        }
        edS = wasVoiced ? edS + (ed[I] - edS) * .6 : ed[I];
        sh += edS;
        C.note[I] = static_cast<float> ((fx.robot > .5 ? robotNote : tg) + ed[I]);
        if (fx.robot != 0)
            sh = sh * (1 - fx.robot) + (robotNote + ed[I] - mi) * fx.robot;
        if (fx.vib != 0)
        {
            vibT += hop;
            const double ramp = std::clamp ((stable - .12) / .2, 0.0, 1.0);
            sh += std::sin (2 * pi * fx.vibRate * vibT) * .55 * fx.vib * ramp;
        }
        C.shift[I] = static_cast<float> (sh + fx.pitch);
        wasVoiced = true;
    }
    for (int i = 0; i < n; ++i)
        C.center[static_cast<size_t> (i)] = static_cast<float> (c[static_cast<size_t> (i)]);
    return C;
}

std::vector<Segment> segments (const Curve& cv)
{
    std::vector<Segment> segs;
    const auto& N = cv.note;
    const int n = static_cast<int> (N.size());
    int i = 0;
    while (i < n)
    {
        const float v = N[static_cast<size_t> (i)];
        if (std::isnan (v))
        {
            ++i;
            continue;
        }
        int j = i;
        while (j + 1 < n && N[static_cast<size_t> (j + 1)] == v)
            ++j;
        if (j - i >= 4)
            segs.push_back ({ i, j, v });
        i = j + 1;
    }
    return segs;
}

std::vector<float> psola (const std::vector<float>& x, double sr, const std::vector<float>& f0, double hop, const std::vector<float>& shift, double formant)
{
    const long N = static_cast<long> (x.size());
    const double hopS = hop * sr;
    const long nF = static_cast<long> (f0.size());
    const double uvP = std::round (sr * .005);
    if (nF == 0 || N == 0)
        return x;
    const auto f0At = [&] (double i) { return f0[static_cast<size_t> (std::clamp (static_cast<long> (std::floor (i / hopS)), 0L, nF - 1))]; };
    const auto shAt = [&] (double i)
    {
        const double p = i / hopS;
        const long f = std::clamp (static_cast<long> (std::floor (p)), 0L, nF - 1), g = std::min (nF - 1, f + 1);
        const double u = p - static_cast<double> (f);
        return shift[static_cast<size_t> (f)] * (1 - u) + shift[static_cast<size_t> (g)] * u;
    };
    // analysis marks: one per period where voiced (nudged onto waveform peaks), every 5 ms elsewhere
    std::vector<long> marks;
    std::vector<double> per;
    std::vector<bool> voi;
    double t = 0, lastV = -1e9;
    while (t < N)
    {
        const double f = f0At (t);
        if (f > 0)
        {
            const double P = sr / f;
            long m = std::lround (t);
            if (t - lastV > P * 1.5)
            {
                long best = m;
                double bv = -1;
                for (long j = m; j < std::min (N, static_cast<long> (m + P)); ++j)
                    if (std::abs (x[static_cast<size_t> (j)]) > bv)
                    {
                        bv = std::abs (x[static_cast<size_t> (j)]);
                        best = j;
                    }
                m = best;
            }
            else
            {
                long best = m;
                double bv = -1;
                const long r = std::lround (P * .2);
                for (long j = std::max (0L, m - r); j <= std::min (N - 1, m + r); ++j)
                    if (std::abs (x[static_cast<size_t> (j)]) > bv)
                    {
                        bv = std::abs (x[static_cast<size_t> (j)]);
                        best = j;
                    }
                m = best;
            }
            marks.push_back (m);
            per.push_back (P);
            voi.push_back (true);
            lastV = static_cast<double> (m);
            t = static_cast<double> (m) + P;
        }
        else
        {
            marks.push_back (std::lround (t));
            per.push_back (uvP);
            voi.push_back (false);
            t += uvP;
        }
    }
    std::vector<float> y (x.size(), 0.0f), ws (x.size(), 0.0f);
    double to = static_cast<double> (marks[0]);
    size_t k = 0;
    while (to < N)
    {
        while (k + 1 < marks.size() && std::abs (static_cast<double> (marks[k + 1]) - to) <= std::abs (static_cast<double> (marks[k]) - to))
            ++k;
        const long m = marks[k];
        const double P = per[k];
        const double ratio = voi[k] ? std::pow (2.0, shAt (to) / 12) : 1, Pout = P / ratio;
        // a grain of two periods around the mark, read faster or slower to move the formants
        const double H = std::max (P, Pout) / formant;
        const long h = std::max (2L, std::lround (H));
        for (long j = -h; j <= h; ++j)
        {
            const long o = std::lround (to) + j;
            if (o < 0 || o >= N)
                continue;
            const double src = static_cast<double> (m) + static_cast<double> (j) * formant;
            const auto a = static_cast<long> (std::floor (src));
            if (a < 0 || a + 1 >= N)
                continue;
            const double w = .5 + .5 * std::cos (pi * static_cast<double> (j) / static_cast<double> (h + 1));
            const double s = x[static_cast<size_t> (a)] + (x[static_cast<size_t> (a + 1)] - x[static_cast<size_t> (a)]) * (src - static_cast<double> (a));
            y[static_cast<size_t> (o)] += static_cast<float> (s * w);
            ws[static_cast<size_t> (o)] += static_cast<float> (w);
        }
        to += std::max (1.0, Pout);
    }
    for (size_t i = 0; i < y.size(); ++i)
        y[i] = ws[i] > .05f ? y[i] / std::max (ws[i], .55f) : 0.0f;
    return y;
}

std::vector<float> breaths (const std::vector<float>& x, double sr, const std::vector<float>& f0, const std::vector<float>& rms, double hop, double amt)
{
    const int nF = static_cast<int> (f0.size());
    const double hopS = hop * sr;
    std::vector<float> vr;
    float mx = 0;
    for (int i = 0; i < nF; ++i)
    {
        if (f0[static_cast<size_t> (i)] > 0)
            vr.push_back (rms[static_cast<size_t> (i)]);
        mx = std::max (mx, rms[static_cast<size_t> (i)]);
    }
    if (vr.size() < 10 || ! (amt > 0))
        return x;
    std::sort (vr.begin(), vr.end());
    const float med = vr[vr.size() >> 1];
    constexpr int guard = 6;
    std::vector<int> dist (static_cast<size_t> (nF));
    int last = -1000000;
    for (int i = 0; i < nF; ++i)
    {
        if (f0[static_cast<size_t> (i)] > 0)
            last = i;
        dist[static_cast<size_t> (i)] = i - last;
    }
    last = 1000000;
    for (int i = nF - 1; i >= 0; --i)
    {
        if (f0[static_cast<size_t> (i)] > 0)
            last = i;
        dist[static_cast<size_t> (i)] = std::min (dist[static_cast<size_t> (i)], last - i);
    }
    std::vector<bool> isB (static_cast<size_t> (nF));
    for (int i = 0; i < nF; ++i)
    {
        const auto I = static_cast<size_t> (i);
        isB[I] = f0[I] <= 0 && dist[I] > guard && rms[I] > mx * .004f && rms[I] < med * .5f;
    }
    std::vector<float> gf (static_cast<size_t> (nF), 1.0f);
    const auto low = static_cast<float> (1 - amt * .92);
    for (int i = 0; i < nF;)
    {
        if (! isB[static_cast<size_t> (i)])
        {
            ++i;
            continue;
        }
        int j = i;
        while (j + 1 < nF && isB[static_cast<size_t> (j + 1)])
            ++j;
        if (j - i >= 11)
            for (int k = i; k <= j; ++k)
                gf[static_cast<size_t> (k)] = low;
        i = j + 1;
    }
    auto g2 = gf;
    for (int i = 1; i < nF - 1; ++i)
        g2[static_cast<size_t> (i)] = (gf[static_cast<size_t> (i - 1)] + gf[static_cast<size_t> (i)] + gf[static_cast<size_t> (i + 1)]) / 3;
    std::vector<float> y (x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double p = static_cast<double> (i) / hopS;
        const int f = std::min (nF - 1, static_cast<int> (std::floor (p))), g = std::min (nF - 1, f + 1);
        const double u = p - f;
        y[i] = static_cast<float> (x[i] * (g2[static_cast<size_t> (f)] * (1 - u) + g2[static_cast<size_t> (g)] * u));
    }
    return y;
}

std::vector<float> whisper (const std::vector<float>& x)
{
    constexpr int n = 1024, H = n >> 1, SM = 5;
    std::vector<double> cum (H + 2), mag (H + 1);
    Rng r { 11 };
    return stft (x, n, 256, [&] (std::vector<double>& re, std::vector<double>& im, int)
    {
        // smooth the spectrum across ~400 Hz so the harmonics (the pitch) melt into the tone colour
        for (int i = 0; i <= H; ++i)
            mag[static_cast<size_t> (i)] = std::hypot (re[static_cast<size_t> (i)], im[static_cast<size_t> (i)]);
        cum[0] = 0;
        for (int i = 0; i <= H; ++i)
            cum[static_cast<size_t> (i + 1)] = cum[static_cast<size_t> (i)] + mag[static_cast<size_t> (i)];
        for (int i = 0; i <= H; ++i)
        {
            const int a = std::max (0, i - SM), z = std::min (H, i + SM);
            const double m = (cum[static_cast<size_t> (z + 1)] - cum[static_cast<size_t> (a)]) / (z - a + 1), ph = r.next() * 2 * pi;
            re[static_cast<size_t> (i)] = m * std::cos (ph);
            im[static_cast<size_t> (i)] = m * std::sin (ph);
        }
    });
}

int harmInterval (double note, const juce::String& code, const std::array<bool, 12>& mask)
{
    static const std::map<juce::String, int> semi { { "+3", 4 }, { "+4", 5 }, { "+5", 7 }, { "+6", 9 }, { "+8", 12 }, { "-3", -3 }, { "-4", -5 }, { "-5", -7 }, { "-6", -8 }, { "-8", -12 } };
    static const std::map<juce::String, int> steps { { "+3", 2 }, { "+4", 3 }, { "+5", 4 }, { "+6", 5 }, { "-3", -2 }, { "-4", -3 }, { "-5", -4 }, { "-6", -5 } };
    const auto it = semi.find (code);
    if (it == semi.end())
        return 0;
    const bool all = std::all_of (mask.begin(), mask.end(), [] (bool b) { return b; });
    const auto ok = [&mask] (int m) { return mask[static_cast<size_t> (((m % 12) + 12) % 12)]; };
    if (code.length() > 1 && code[1] == '8')
        return it->second;
    if (all)
        return it->second;
    int base = static_cast<int> (std::lround (note));
    for (int k = 0; k <= 6; ++k)
    {
        if (ok (base + k))
        {
            base += k;
            break;
        }
        if (ok (base - k))
        {
            base -= k;
            break;
        }
    }
    int x = base;
    const int st = steps.at (code), d = st > 0 ? 1 : -1;
    for (int c = 0; c < std::abs (st);)
    {
        x += d;
        if (ok (x))
            ++c;
    }
    return x - base;
}

namespace
{
double blep (double t, double dt)
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1;
    }
    if (t > 1 - dt)
    {
        t = (t - 1) / dt;
        return t * t + t + t + 1;
    }
    return 0;
}
// stft with a second signal whose spectrum comes along (the vocoder's)
std::vector<float> stft2 (const std::vector<float>& x, const std::vector<float>& x2, int n, int hop,
                          const std::function<void (std::vector<double>&, std::vector<double>&, std::vector<double>&, std::vector<double>&)>& fn)
{
    std::vector<double> re2 (static_cast<size_t> (n)), im2 (static_cast<size_t> (n));
    const auto w = sineWin (n);
    long s = -n + hop;
    const long N = static_cast<long> (x.size());
    return stft (x, n, hop, [&] (std::vector<double>& re, std::vector<double>& im, int)
    {
        for (int i = 0; i < n; ++i)
        {
            const long j = s + i;
            re2[static_cast<size_t> (i)] = j >= 0 && j < N && static_cast<size_t> (j) < x2.size() ? x2[static_cast<size_t> (j)] * w[static_cast<size_t> (i)] : 0;
            im2[static_cast<size_t> (i)] = 0;
        }
        fft (re2, im2, false);
        fn (re, im, re2, im2);
        s += hop;
    });
}
} // namespace

std::vector<float> vocoder (const std::vector<float>& y, double sr, const std::vector<float>& f0, double hop, const std::vector<float>& shift)
{
    const size_t N = y.size();
    const double hopS = hop * sr;
    const long nF = static_cast<long> (f0.size());
    std::vector<float> car (N);
    Rng r { 7 };
    std::vector<double> ft (static_cast<size_t> (nF));
    for (long f = 0; f < nF; ++f)
        ft[static_cast<size_t> (f)] = f0[static_cast<size_t> (f)] > 0 ? f0[static_cast<size_t> (f)] * std::pow (2.0, shift[static_cast<size_t> (f)] / 12) : 0;
    double p1 = 0, p2 = 0, vs = 0, fr = 220;
    for (size_t i = 0; i < N; ++i)
    {
        const long f = std::min (nF - 1, static_cast<long> (std::floor (static_cast<double> (i) / hopS)));
        const double fz = nF > 0 ? ft[static_cast<size_t> (f)] : 0;
        if (fz > 0)
            fr += (fz - fr) * .02;
        vs += ((fz > 0 ? 1 : 0) - vs) * .004;
        const double d1 = std::min (.45, fr / sr), d2 = d1 / 2;
        p1 += d1;
        if (p1 >= 1)
            p1 -= 1;
        p2 += d2;
        if (p2 >= 1)
            p2 -= 1;
        car[i] = static_cast<float> (((2 * p1 - 1 - blep (p1, d1)) + .3 * (2 * p2 - 1 - blep (p2, d2))) * vs + (r.next() * 2 - 1) * (1 - vs) * .7);
    }
    const int n = sr > 32000 ? 1024 : 512, H = n >> 1, SM = std::max (2, static_cast<int> (std::lround (260 / (sr / n))));
    std::vector<double> cv (static_cast<size_t> (H + 2)), cc (static_cast<size_t> (H + 2));
    return stft2 (car, y, n, n >> 2, [&] (std::vector<double>& re, std::vector<double>& im, std::vector<double>& re2, std::vector<double>& im2)
    {
        cv[0] = 0;
        cc[0] = 0;
        for (int i = 0; i <= H; ++i)
        {
            const auto I = static_cast<size_t> (i);
            cv[I + 1] = cv[I] + std::hypot (re2[I], im2[I]);
            cc[I + 1] = cc[I] + std::hypot (re[I], im[I]);
        }
        for (int i = 0; i <= H; ++i)
        {
            const int a = std::max (0, i - SM), z = std::min (H, i + SM);
            const double g = (cv[static_cast<size_t> (z + 1)] - cv[static_cast<size_t> (a)]) / ((cc[static_cast<size_t> (z + 1)] - cc[static_cast<size_t> (a)]) + 1e-9);
            re[static_cast<size_t> (i)] *= g;
            im[static_cast<size_t> (i)] *= g;
        }
    });
}

Processed process (std::vector<float> x, double sr, const std::vector<float>& f0, const std::vector<float>& rms, double hop, const Tune& tune, const Fx& fx,
                   const Harm& h, bool cleanOn, double breath, const std::array<bool, 12>& mask, const std::vector<Edit>& edits)
{
    if (cleanOn && breath > 0)
        x = breaths (x, sr, f0, rms, hop, breath);
    ShiftFx sfx { fx.pitch, fx.robot, fx.vib, fx.vibRate };
    Processed out;
    out.curve = shiftCurve (f0, hop, tune, mask, sfx, edits);
    const auto& shift = out.curve.shift;
    const double formant = std::pow (2.0, fx.formant / 12);
    auto y = psola (x, sr, f0, hop, shift, formant);
    const auto layer = [&] (double dv, double g)
    {
        auto sh = shift;
        for (auto& q : sh)
            q = static_cast<float> (q + dv);
        const auto v = psola (x, sr, f0, hop, sh, formant);
        for (size_t i = 0; i < y.size(); ++i)
            y[i] += static_cast<float> (v[i] * g);
    };
    if (fx.octave > 0)
        layer (-12, fx.octave * .75);
    if (fx.octup > 0)
        layer (12, fx.octup * .6);
    // vocoder and whisper replace part of the voice, at the same loudness
    const auto blend = [&y] (const std::vector<float>& w, double a)
    {
        double e1 = 0, e2 = 0;
        for (size_t i = 0; i < y.size() && i < w.size(); i += 4)
        {
            e1 += y[i] * y[i];
            e2 += w[i] * w[i];
        }
        const double g = e2 > 0 ? std::sqrt (e1 / e2) * .9 : 1;
        for (size_t i = 0; i < y.size() && i < w.size(); ++i)
            y[i] = static_cast<float> (y[i] * (1 - a) + w[i] * g * a);
    };
    if (fx.vocoder > 0)
        blend (vocoder (y, sr, f0, hop, shift), fx.vocoder);
    if (fx.whisper > 0)
        blend (whisper (y), fx.whisper);
    std::vector<juce::String> voices;
    for (auto& c : { h.a, h.b })
        if (c != "off" && c.isNotEmpty() && harmInterval (60, c, { true, true, true, true, true, true, true, true, true, true, true, true }) != 0)
            voices.push_back (c);
    if (! voices.empty())
    {
        // each voice sung twice (a little early or late, slightly off pitch, a touch different in size), one left, one right
        auto L = y, R = y;
        const size_t n = shift.size();
        const auto pan = [] (double p) { return std::make_pair (std::cos ((p + 1) * pi / 4), std::sin ((p + 1) * pi / 4)); };
        int vi = 0;
        for (auto& code : voices)
        {
            std::vector<float> iv (n);
            double cur = 0;
            bool have = false;
            for (size_t i = 0; i < n; ++i)
            {
                if (! std::isnan (out.curve.note[i]))
                {
                    const int t = harmInterval (out.curve.note[i], code, mask);
                    cur = have ? cur + (t - cur) * .6 : t;
                    have = true;
                }
                iv[i] = static_cast<float> (cur);
            }
            for (int cp = 0; cp < 2; ++cp)
            {
                Rng r { static_cast<uint32_t> (101 + vi * 17 + cp * 5) };
                std::vector<float> hv (n);
                double dv = 0, goal = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    if (i % 25 == 0)
                        goal = (r.next() * 2 - 1) * h.loose * .2;
                    dv += (goal - dv) * .08;
                    hv[i] = static_cast<float> (shift[i] + iv[i] + dv);
                }
                const auto v = psola (x, sr, f0, hop, hv, formant * std::pow (2.0, (r.next() - .5) * h.loose * .9 / 12));
                const auto delay = static_cast<size_t> (std::lround (sr * (.006 + h.loose * (.012 + r.next() * .02))));
                const double side = (cp != 0 ? 1 : -1) * (vi != 0 ? -1 : 1) * (cp != 0 ? .6 + .4 * (voices.size() == 1 ? 1 : 0) : 1);
                const auto [gl, gr] = pan (std::clamp (side * h.width, -1.0, 1.0));
                const double g = h.level * .6 / std::sqrt (static_cast<double> (voices.size()));
                for (size_t i = delay; i < y.size(); ++i)
                {
                    const double s = v[i - delay] * g;
                    L[i] += static_cast<float> (s * gl);
                    R[i] += static_cast<float> (s * gr);
                }
            }
            ++vi;
        }
        y = L;
        out.y2 = R;
    }
    // overlapping grains and layers can peak high: anything above 0.8 is rounded off
    for (auto* z : { &y, &out.y2 })
        for (auto& v : *z)
        {
            const float m = std::abs (v);
            if (m > .8f)
                v = (v < 0 ? -1.0f : 1.0f) * static_cast<float> (.8 + .19 * std::tanh ((m - .8) / .19));
        }
    out.y = std::move (y);
    return out;
}

bool neutral (const Tune& tune, const Fx& fx, const Harm& h, bool cleanOn, double breath, bool hasEdits)
{
    const auto harmOn = [] (const juce::String& c) { return c == "+3" || c == "+4" || c == "+5" || c == "+6" || c == "+8" || c == "-3" || c == "-4" || c == "-5" || c == "-6" || c == "-8"; };
    return ! tune.on && fx.pitch == 0 && fx.formant == 0 && fx.robot == 0 && fx.whisper == 0 && fx.vocoder == 0 && fx.octave == 0 && fx.octup == 0 && fx.vib == 0
        && ! harmOn (h.a) && ! harmOn (h.b) && ! (cleanOn && breath > 0) && ! hasEdits;
}

std::optional<Key> detectKey (const std::vector<std::pair<std::vector<float>, std::vector<float>>>& tracks, std::optional<Key> prefer)
{
    static const double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    double h[12] {};
    int n = 0;
    for (auto& [f0, conf] : tracks)
        for (size_t i = 0; i < f0.size(); ++i)
            if (f0[i] > 0)
            {
                const double m = 69 + 12 * std::log2 (f0[i] / 440.0), r = std::round (m);
                h[((static_cast<int> (r) % 12) + 12) % 12] += (i < conf.size() && conf[i] > 0 ? conf[i] : .8) * std::max (0.0, 1 - std::abs (m - r) * 1.6);
                ++n;
            }
    if (n < 30)
        return std::nullopt;
    const auto corr = [] (const double* a, const double* b)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < 12; ++i)
        {
            ma += a[i] / 12;
            mb += b[i] / 12;
        }
        double num = 0, da = 0, db = 0;
        for (int i = 0; i < 12; ++i)
        {
            num += (a[i] - ma) * (b[i] - mb);
            da += (a[i] - ma) * (a[i] - ma);
            db += (b[i] - mb) * (b[i] - mb);
        }
        return da > 0 && db > 0 ? num / std::sqrt (da * db) : 0.0;
    };
    std::vector<Key> res;
    for (const bool mi : { false, true })
        for (int key = 0; key < 12; ++key)
        {
            double prof[12];
            for (int pc = 0; pc < 12; ++pc)
                prof[pc] = (mi ? minor : major)[((pc - key) % 12 + 12) % 12];
            res.push_back ({ key, mi, corr (h, prof) });
        }
    std::stable_sort (res.begin(), res.end(), [] (const Key& a, const Key& b) { return a.r > b.r; });
    // a melody often fits two keys with the same notes: if the song's key is a close second, go with the song
    if (prefer)
        for (size_t i = 1; i < res.size(); ++i)
            if (res[i].key == prefer->key && res[i].minor == prefer->minor)
            {
                if (res[0].r - res[i].r < .08)
                    std::rotate (res.begin(), res.begin() + static_cast<long> (i), res.begin() + static_cast<long> (i) + 1);
                break;
            }
    res[0].r = std::round (res[0].r * 1000) / 1000;
    return res[0];
}
} // namespace bb::dsp::vdsp
