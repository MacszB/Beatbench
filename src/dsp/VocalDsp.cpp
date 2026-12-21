#include "dsp/VocalDsp.h"

#include <cmath>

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
} // namespace bb::dsp::vdsp
