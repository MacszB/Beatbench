#include "vocals/AiVocal.h"

#include "io/Download.h"
#include "platform/AppPaths.h"
#include "vocals/Pronounce.h"

#include <onnxruntime_c_api.h>
#include <world/cheaptrick.h>
#include <world/d4c.h>
#include <world/harvest.h>
#include <world/synthesis.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace bb::voice
{
namespace
{
using juce::String;
using Sound = std::vector<double>;
constexpr int modelRate = 24000;
constexpr double frame = .005; // WORLD's step
constexpr int styleSize = 256;

const char* const place = "https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX/resolve/1939ad2a8e416c0acfeecc08a694d14ef25f2231/";
constexpr juce::int64 modelBytes = 92361116, singerBytes = 522240;
const io::FileOffer modelOffer { String (place) + "onnx/model_quantized.onnx", "fbae9257e1e05ffc727e951ef9b9c98418e6d79f1c9b6b13bd59f5c9028a1478", modelBytes };
const char* const modelName = "kokoro-v1.0-q8.onnx";
} // namespace

const std::vector<Singer>& singers()
{
    static const std::vector<Singer> all {
        { "heart", "Heart", "a warm woman's voice", "af_heart", "d583ccff3cdca2f7fae535cb998ac07e9fcb90f09737b9a41fa2734ec44a8f0b", 57 },
        { "bella", "Bella", "a bright woman's voice", "af_bella", "f69d836209b78eb8c66e75e3cda491e26ea838a3674257e9d4e5703cbaf55c8b", 57 },
        { "nova", "Nova", "a cool woman's voice", "af_nova", "18778272caa0d0eebaea251c35fd635f038434f9eee5e691d02a174bd328414f", 57 },
        { "aoede", "Aoede", "a light woman's voice", "af_aoede", "4a004c33430762e2461eedb2013fad808ef4ab3121f5300f554476caf58d8361", 57 },
        { "kore", "Kore", "a clear woman's voice", "af_kore", "9be5221b6a941c04b561959b8ff0b06e809444dcc4ab7e75a7b23606f691819e", 57 },
        { "sarah", "Sarah", "a calm woman's voice", "af_sarah", "4409fbc125afabacc615d94db5398d847006a737b0247d6892b7a9a0007a2f0a", 57 },
        { "nicole", "Nicole", "a whispering woman's voice", "af_nicole", "cd2191ab31b914ed7b318416b0e4440fdf392ddad9106a060819aa600a64f59a", 57 },
        { "emma", "Emma", "a British woman's voice", "bf_emma", "669fe0647f9dd04fcab92f1439a40eeb4c8b4ab1f82e4996fe3d918ce4a63b73", 57 },
        { "isabella", "Isabella", "a soft British woman's voice", "bf_isabella", "3754352c4aaa46d17f27654ab7518d65b62ad6163a0f55a5f4330c2da2c4e94f", 57 },
        { "michael", "Michael", "a man's voice", "am_michael", "1d1f21dd8da39c30705cd4c75d039d265e9bc4a2a93ed09bc9e1b1225eb95ba1", 48 },
        { "puck", "Puck", "a lively man's voice", "am_puck", "fcf73c989033e9233e0b98713eca600c8c74dcc1614b37009d5450ff4a2274a0", 50 },
        { "fenrir", "Fenrir", "a strong man's voice", "am_fenrir", "c27989f741f7ee34d273a39d8a595cc0837d35f5ced9a29b7cc162614616df43", 48 },
        { "onyx", "Onyx", "a deep man's voice", "am_onyx", "da5d135b424164916d75a68ffb4c2abce3d7d5ccc82dd1ee6cf447ce286145e6", 45 },
        { "echo", "Echo", "a cool man's voice", "am_echo", "3968b92c3c4cd1c4416dbded36c13eaa388a90d5788d02a13e4d781f5f8cf3c3", 48 },
        { "george", "George", "a British man's voice", "bm_george", "c4b235a4c1f2cd3b939fed08b899ce9385638b763f7b73a59616c4fc9bd6c9bc", 48 },
        { "fable", "Fable", "a British storyteller's voice", "bm_fable", "f889083196807b4adb15e9204252165f503b8d33d3982e681c52443c49d798f1", 50 },
    };
    return all;
}

int singerFor (const String& said)
{
    const auto t = " " + said.toLowerCase().replaceCharacters (",.!?-'", "      ") + " ";
    const auto any = [&t] (std::initializer_list<const char*> ws) { return std::any_of (ws.begin(), ws.end(), [&t] (auto* w) { return t.contains (String (" ") + w + " "); }); };
    const auto& all = singers();
    const auto at = [&all] (const char* id) { return static_cast<int> (std::find_if (all.begin(), all.end(), [id] (auto& s) { return String (s.id) == id; }) - all.begin()); };
    for (auto& s : all)
        if (String (s.id) != "heart" && String (s.id) != "echo" && any ({ s.id })) // (words that mean something else, too)
            return at (s.id);
    const bool woman = any ({ "woman", "women", "female", "girl", "girls", "lady", "she", "her" }), man = any ({ "man", "men", "male", "guy", "boy", "dude", "he", "his" });
    if (any ({ "british", "english", "london", "posh" }))
        return at (man ? "george" : "emma");
    if (any ({ "whisper", "whispering", "whispered", "asmr", "breathy" }) && ! man)
        return at ("nicole");
    if (any ({ "deep", "low", "dark" }) && ! woman)
        return at ("onyx");
    if (any ({ "storyteller", "narrator" }))
        return at ("fable");
    if (man)
        return any ({ "strong", "powerful", "aggressive", "angry" }) ? at ("fenrir") : any ({ "lively", "happy", "funny", "young" }) ? at ("puck") : any ({ "cool", "chill" }) ? at ("echo") : at ("michael");
    if (woman)
        return any ({ "bright", "happy", "pop" }) ? at ("bella") : any ({ "soft", "calm", "gentle" }) ? at ("sarah") : any ({ "cool", "cold", "robotic", "robot" }) ? at ("nova") : any ({ "light", "high", "angelic" }) ? at ("aoede") : at ("heart");
    return -1;
}

const char* const sampleWords = "Turn the music up tonight";

const std::vector<Named>& ways()
{
    static const std::vector<Named> all { { "spoken", "Spoken", "Said the way a person would" }, { "note", "On one note", "Sung and held on one note, so you can play it like an instrument in the piano roll" }, { "tune", "Auto-tuned", "The ups and downs of the voice, moved onto the notes of the song's key" },
                                          { "song", "To your song", "Performed: every syllable on the beat of your song and on its notes, rapped or sung to fit it" } };
    return all;
}

const std::vector<Named>& effects()
{
    static const std::vector<Named> all {
        { "none", "Clean", "Just the voice" }, { "whisper", "Whisper", "Only the breath" }, { "robot", "Robot", "On one flat pitch, a little metallic" }, { "demon", "Demon", "Much deeper and bigger" }, { "tiny", "Tiny", "High and small" },
        { "phone", "Phone", "Thin and a little broken up, like a call" }, { "stutter", "Stutter", "The beginning repeats in time with the beat" }, { "wide", "Wide", "Doubled left and right" }, { "harmony", "Harmony", "Two more voices sing along, in the song's key" } };
    return all;
}

Effect effectFor (const String& said)
{
    const auto t = " " + said.toLowerCase().replaceCharacters (",.!?-'", "      ") + " ";
    static const std::vector<std::pair<Effect, juce::StringArray>> words {
        { Effect::whisper, { "whisper", "whispers", "whispered", "whispering", "asmr", "breathy" } }, { Effect::robot, { "robot", "robots", "robotic", "android", "vocoder" } },
        { Effect::demon, { "demon", "demonic", "demons", "devil", "monster", "evil" } }, { Effect::tiny, { "tiny", "chipmunk", "helium", "squeaky", "sped up" } },
        { Effect::phone, { "phone", "telephone", "radio", "walkie talkie", "lo fi", "lofi" } }, { Effect::stutter, { "stutter", "stutters", "stuttered", "stuttering", "stuttery", "glitchy", "glitched" } },
        { Effect::wide, { "wide", "doubled", "stereo" } }, { Effect::harmony, { "harmony", "harmonies", "harmonised", "harmonized", "choir", "gospel" } } };
    for (auto& [e, list] : words)
        for (auto& w : list)
            if (t.contains (" " + w + " "))
                return e;
    return Effect::none;
}

// --- shaping -------------------------------------------------------------------------------------------------------
namespace
{
Sound trimmed (const Sound& x)
{
    const int n = modelRate / 200, size = static_cast<int> (x.size());
    std::vector<double> sum (x.size() + 1, 0);
    for (size_t i = 0; i < x.size(); ++i)
        sum[i + 1] = sum[i] + x[i] * x[i];
    double top = 0;
    std::vector<double> e (x.size());
    for (int i = 0; i < size; ++i)
    {
        const int a = std::max (0, i - n / 2), b = std::min (size, i + n / 2);
        e[static_cast<size_t> (i)] = std::sqrt (std::max (0.0, sum[static_cast<size_t> (b)] - sum[static_cast<size_t> (a)]) / n);
        top = std::max (top, e[static_cast<size_t> (i)]);
    }
    int first = 0, last = size - 1;
    while (first < last && e[static_cast<size_t> (first)] <= top * .02)
        ++first;
    while (last > first && e[static_cast<size_t> (last)] <= top * .02)
        --last;
    first = std::max (0, first - modelRate / 100);
    last = std::min (size, last + modelRate / 25);
    Sound y (x.begin() + first, x.begin() + last);
    const size_t a = modelRate / 500, b = modelRate / 40;
    if (y.size() > a + b)
    {
        for (size_t i = 0; i < a; ++i)
            y[i] *= static_cast<double> (i) / a;
        for (size_t i = 0; i < b; ++i)
            y[y.size() - 1 - i] *= std::pow (static_cast<double> (i) / b, 2);
    }
    return y;
}

// The voice taken apart by WORLD: its pitch, its colour (what makes the words) and its breath, one set every 5 ms.
struct Parts
{
    int fft = 0;
    std::vector<double> f0, level;
    std::vector<std::vector<double>> colour, breath;
    size_t size() const { return f0.size(); }
};
std::vector<double*> rows (std::vector<std::vector<double>>& m)
{
    std::vector<double*> r;
    for (auto& x : m)
        r.push_back (x.data());
    return r;
}

Parts apart (const Sound& x)
{
    Parts p;
    const int len = static_cast<int> (x.size());
    HarvestOption h;
    InitializeHarvestOption (&h);
    h.f0_floor = 60;
    h.f0_ceil = 600;
    h.frame_period = frame * 1000;
    const int n = GetSamplesForHarvest (modelRate, len, h.frame_period);
    std::vector<double> t (static_cast<size_t> (n));
    p.f0.resize (static_cast<size_t> (n));
    Harvest (x.data(), len, modelRate, &h, t.data(), p.f0.data());
    CheapTrickOption c;
    InitializeCheapTrickOption (modelRate, &c);
    p.fft = c.fft_size;
    p.colour.assign (p.f0.size(), std::vector<double> (static_cast<size_t> (p.fft / 2 + 1)));
    p.breath = p.colour;
    auto sp = rows (p.colour), ap = rows (p.breath);
    CheapTrick (x.data(), len, modelRate, t.data(), p.f0.data(), n, &c, sp.data());
    D4COption d;
    InitializeD4COption (&d);
    D4C (x.data(), len, modelRate, t.data(), p.f0.data(), n, p.fft, &d, ap.data());
    for (size_t i = 0; i < p.size(); ++i)
    {
        double e = 1e-12;
        const auto a = static_cast<size_t> (static_cast<double> (i) * frame * modelRate);
        for (size_t j = a; j < std::min (x.size(), a + 240); ++j)
            e += x[j] * x[j] / 240;
        p.level.push_back (std::sqrt (e));
    }
    return p;
}

Sound together (Parts& p)
{
    Sound y (static_cast<size_t> (static_cast<double> (p.size() - 1) * frame * modelRate) + 1);
    auto sp = rows (p.colour), ap = rows (p.breath);
    Synthesis (p.f0.data(), static_cast<int> (p.size()), sp.data(), ap.data(), p.fft, frame * 1000, modelRate, static_cast<int> (y.size()), y.data());
    return y;
}

double hz (double note) { return 440 * std::pow (2, (note - 69) / 12); }
double noteOf (double f) { return 69 + 12 * std::log2 (f / 440); }

double middle (std::vector<double> v)
{
    if (v.empty())
        return 0;
    std::nth_element (v.begin(), v.begin() + static_cast<std::ptrdiff_t> (v.size() / 2), v.end());
    return v[v.size() / 2];
}
double usualNote (const Parts& p)
{
    std::vector<double> v;
    for (const double f : p.f0)
        if (f > 0)
            v.push_back (noteOf (f));
    return v.empty() ? 55 : middle (v);
}

// Held on one note: a short glide in, the last vowel as long as it takes, vibrato at the end.
Parts onNote (const Parts& p, double note, double seconds)
{
    const auto n = p.size();
    const double top = *std::max_element (p.level.begin(), p.level.end());
    // the steadiest loud stretch of the last vowel is what gets longer
    std::pair<size_t, size_t> run { 0, 0 };
    double bestRun = -1;
    for (size_t i = 0; i < n;)
    {
        if (p.f0[i] <= 0 || p.level[i] < top * .45)
        {
            ++i;
            continue;
        }
        size_t e = i, last = i;
        for (; e < n && e - last <= 3; ++e)
            if (p.f0[e] > 0 && p.level[e] >= top * .45)
                last = e;
        const double worth = static_cast<double> (last - i) + static_cast<double> (i) * .3;
        if ((last - i >= 8 || bestRun < 0) && worth > bestRun)
        {
            bestRun = worth;
            run = { i, last };
        }
        i = e;
    }
    const auto len = run.second - run.first;
    const size_t a = run.first + len / 4, b = std::max (a + 1, run.first + len * 3 / 4);
    const double more = std::max (0.0, seconds / frame - static_cast<double> (n));
    std::vector<double> walk;
    for (size_t i = 0; i < a; ++i)
        walk.push_back (static_cast<double> (i));
    const auto held = static_cast<size_t> (static_cast<double> (b - a) + more);
    for (size_t i = 0; i < held; ++i)
        walk.push_back (static_cast<double> (a) + static_cast<double> (b - a) * static_cast<double> (i) / static_cast<double> (std::max<size_t> (1, held - 1)));
    for (size_t i = b; i < n; ++i)
        walk.push_back (static_cast<double> (i));
    Parts q;
    q.fft = p.fft;
    for (size_t i = 0; i < walk.size(); ++i)
    {
        const auto lo = std::min (n - 1, static_cast<size_t> (walk[i])), hi = std::min (n - 1, lo + 1);
        const double w = walk[i] - static_cast<double> (lo), s = static_cast<double> (i) * frame;
        std::vector<double> c (p.colour[lo].size()), br (c.size());
        for (size_t k = 0; k < c.size(); ++k)
        {
            c[k] = std::exp (std::log (p.colour[lo][k]) * (1 - w) + std::log (p.colour[hi][k]) * w);
            br[k] = p.breath[lo][k] * (1 - w) + p.breath[hi][k] * w;
        }
        q.colour.push_back (std::move (c));
        q.breath.push_back (std::move (br));
        q.level.push_back (p.level[lo]);
        const double cents = -70 * std::exp (-s / .035) + 22 * std::clamp ((s - .3) / .4, 0.0, 1.0) * std::sin (2 * std::numbers::pi * 5.3 * s);
        q.f0.push_back (p.f0[lo] > 0 ? hz (note + cents / 100) : 0);
    }
    return q;
}

int inKey (double note, int key, bool minor)
{
    static constexpr int scales[2][7] { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } };
    int best = 0;
    double off = 1e9;
    for (int n = static_cast<int> (note) - 3; n <= static_cast<int> (note) + 4; ++n)
        for (const int d : scales[minor ? 1 : 0])
            if (((n - key) % 12 + 12) % 12 == d && std::abs (n - note) < off)
            {
                off = std::abs (n - note);
                best = n;
            }
    return best;
}

// The melody of speech, a little bigger, on the notes of the key: held at least 90 ms, with a quick slide between them.
void toTune (Parts& p, int key, bool minor)
{
    const double mid = usualNote (p);
    std::vector<double> want (p.size(), 0);
    for (size_t i = 0; i < p.size(); ++i)
        if (p.f0[i] > 0)
        {
            std::vector<double> near;
            for (size_t j = i > 12 ? i - 12 : 0; j < std::min (p.size(), i + 13); ++j)
                if (p.f0[j] > 0)
                    near.push_back (noteOf (p.f0[j]));
            want[i] = inKey (mid + (middle (near) - mid) * 1.6, key, minor);
        }
    double now = 0, slide = 0;
    size_t since = 0;
    for (size_t i = 0; i < p.size(); ++i)
    {
        if (p.f0[i] <= 0)
        {
            since = 1000; // (a new syllable may take a new note at once)
            continue;
        }
        if (want[i] != now && since >= 18)
        {
            now = want[i];
            if (since >= 1000)
                slide = now;
            since = 0;
        }
        ++since;
        slide += (now - slide) * .35;
        p.f0[i] = hz (slide);
    }
}

// Performed: the words where the plan has them, on its notes, the stressed ones louder.
Parts performed (const Parts& p, const Performance& plan, const Feel& feel, double usual)
{
    Parts q;
    q.fft = p.fft;
    const auto n = static_cast<size_t> (plan.seconds / frame) + 1;
    const double sing = std::clamp (feel.melodic, 0.0, 1.0), pull = .6 + .38 * sing;
    size_t leg = 0, syllable = 0, rest = 0;
    double slide = 0;
    std::vector<double> middles; // (how high each syllable was spoken)
    const auto source = [&plan] (double t, size_t& k)
    {
        while (k + 2 < plan.walk.size() && plan.walk[k + 1].first <= t)
            ++k;
        const auto [a, x] = plan.walk[k];
        const auto [b, y] = plan.walk[std::min (k + 1, plan.walk.size() - 1)];
        return b > a ? x + (y - x) * std::clamp ((t - a) / (b - a), 0.0, 1.0) : x;
    };
    for (size_t j = 0, k = 0; j < plan.sung.size(); ++j)
    {
        std::vector<double> v;
        for (double t = plan.sung[j].vowel; t < plan.sung[j].vowelEnd; t += frame)
            if (const auto i = std::min (p.size() - 1, static_cast<size_t> (source (t, k) / frame)); p.f0[i] > 0)
                v.push_back (noteOf (p.f0[i]));
        middles.push_back (v.empty() ? usual : middle (v));
    }
    for (size_t i = 0; i < n; ++i)
    {
        const double t = static_cast<double> (i) * frame, at = std::clamp (source (t, leg) / frame, 0.0, static_cast<double> (p.size() - 1));
        const auto lo = static_cast<size_t> (at), hi = std::min (p.size() - 1, lo + 1);
        const double w = at - static_cast<double> (lo);
        // (a syllable's own consonants belong to it)
        while (syllable + 1 < plan.sung.size() && t >= plan.sung[syllable + 1].start - (plan.sung[syllable + 1].vowel - plan.sung[syllable + 1].start) * .2)
            ++syllable;
        const auto& s = plan.sung[syllable];
        while (rest < plan.rests.size() && t > plan.rests[rest].second)
            ++rest;
        double loud = s.gain * s.gain;
        if (rest < plan.rests.size())
        {
            const auto [a, b] = plan.rests[rest];
            const double fade = .012, quiet = std::min (std::clamp ((t - a + fade) / fade, 0.0, 1.0), std::clamp ((b - t) / fade, 0.0, 1.0));
            loud *= std::max (1e-7, (1 - quiet) * (1 - quiet));
        }
        if (s.last) // (a long note dies away)
            loud *= std::pow (std::clamp ((s.end + .03 - t) / std::max (.05, (s.vowelEnd - s.vowel) * .35), .05, 1.0), 1.2);
        std::vector<double> c (p.colour[lo].size()), br (c.size());
        for (size_t k = 0; k < c.size(); ++k)
        {
            c[k] = std::exp (std::log (p.colour[lo][k]) * (1 - w) + std::log (p.colour[hi][k]) * w) * loud;
            br[k] = p.breath[lo][k] * (1 - w) + p.breath[hi][k] * w;
        }
        q.colour.push_back (std::move (c));
        q.breath.push_back (std::move (br));
        q.level.push_back (p.level[lo]);
        const auto near = static_cast<size_t> (std::lround (at));
        if (p.f0[near] <= 0)
        {
            q.f0.push_back (0);
            continue;
        }
        // to the note with a quick slide, a little of how it was spoken left in it
        const double said = noteOf (p.f0[near]) - middles[syllable], into = t - s.vowel, held = s.vowelEnd - s.vowel;
        double want = s.note + std::clamp (said, -3.0, 3.0) * (1 - pull) - (into < .06 ? .6 * (1 - std::max (0.0, into) / .06) : 0);
        if (held > .28)
            want += .28 * sing * std::clamp ((into - .2) / .25, 0.0, 1.0) * std::sin (2 * std::numbers::pi * 5.4 * into);
        if (s.last && sing < .5) // (rapped: a line falls at its end)
            want -= 3 * (1 - sing) * std::pow (std::clamp ((into - held * .45) / std::max (.05, held * .7), 0.0, 1.0), 1.5);
        slide = slide == 0 ? want : slide + (want - slide) * (.16 + .1 * sing);
        q.f0.push_back (hz (slide));
    }
    return q;
}

// a bigger (below 0) or smaller mouth: the colour moved up or down in frequency
void resize (Parts& p, double semis)
{
    const double by = std::pow (2, -semis / 12);
    for (auto& c : p.colour)
    {
        const auto was = c;
        for (size_t k = 0; k < c.size(); ++k)
        {
            const double at = std::min (static_cast<double> (k) * by, static_cast<double> (c.size() - 1));
            const auto lo = static_cast<size_t> (at), hi = std::min (lo + 1, c.size() - 1);
            c[k] = std::exp (std::log (was[lo]) * (1 - (at - static_cast<double> (lo))) + std::log (was[hi]) * (at - static_cast<double> (lo)));
        }
    }
}
void transpose (Parts& p, double semis)
{
    for (auto& f : p.f0)
        f *= std::pow (2, semis / 12);
}

struct Filter // (the usual formulas for second-order filters)
{
    double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    static Filter pass (double f, bool high)
    {
        const double w = 2 * std::numbers::pi * f / modelRate, c = std::cos (w), al = std::sin (w) / std::numbers::sqrt2, a0 = 1 + al;
        const double k = high ? (1 + c) / 2 : (1 - c) / 2;
        return { k / a0, (high ? -2 : 2) * k / a0, k / a0, -2 * c / a0, (1 - al) / a0 };
    }
    static Filter shelf (double f, double db)
    {
        const double A = std::pow (10, db / 40), w = 2 * std::numbers::pi * f / modelRate, c = std::cos (w), al = std::sin (w) / std::numbers::sqrt2, r = 2 * std::sqrt (A) * al, a0 = (A + 1) - (A - 1) * c + r;
        return { A * ((A + 1) + (A - 1) * c + r) / a0, -2 * A * ((A - 1) + (A + 1) * c) / a0, A * ((A + 1) + (A - 1) * c - r) / a0, 2 * ((A - 1) - (A + 1) * c) / a0, ((A + 1) - (A - 1) * c - r) / a0 };
    }
    void run (Sound& x)
    {
        for (auto& v : x)
        {
            const double y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = v;
            y2 = y1;
            y1 = y;
            v = y;
        }
    }
};

std::vector<float> resampled (const Sound& x, double to)
{
    constexpr int half = 24;
    const double step = modelRate / to; // (always up: 44.1 or 48 kHz)
    std::vector<float> y (static_cast<size_t> (static_cast<double> (x.size()) / step));
    for (size_t i = 0; i < y.size(); ++i)
    {
        const double at = static_cast<double> (i) * step;
        const int base = static_cast<int> (at);
        double s = 0;
        for (int k = base - half + 1; k <= base + half; ++k)
        {
            if (k < 0 || k >= static_cast<int> (x.size()))
                continue;
            const double d = at - k, u = std::numbers::pi * d;
            s += x[static_cast<size_t> (k)] * (std::abs (d) < 1e-9 ? 1 : std::sin (u) / u) * (.5 + .5 * std::cos (u / half));
        }
        y[i] = static_cast<float> (s);
    }
    return y;
}

void add (Sound& to, const Sound& x, double gain, double lateSeconds)
{
    const auto late = static_cast<size_t> (lateSeconds * modelRate);
    if (to.size() < x.size() + late)
        to.resize (x.size() + late, 0);
    for (size_t i = 0; i < x.size(); ++i)
        to[i + late] += x[i] * gain;
}
} // namespace

Made shape (Sound speech, const Ask& a, const Spoken& spoken)
{
    Made m;
    m.ask = a;
    double loudest = 0;
    for (const double v : speech)
        loudest = std::max (loudest, std::abs (v));
    auto syllables = a.way == Way::song ? syllablesOf (spoken) : std::vector<Syllable>();
    const bool performing = ! syllables.empty();
    auto x = loudest <= 1e-4 ? Sound() : performing ? std::move (speech) : trimmed (speech);
    if (x.size() < modelRate / 25)
    {
        m.problem = "Nothing could be heard in that. Try other words.";
        return m;
    }
    std::vector<Sound> sides;
    const auto wants = [&a] (Effect e) { return a.effect == e; };
    if (a.way != Way::spoken || std::abs (a.pitch) > .01 || wants (Effect::whisper) || wants (Effect::robot) || wants (Effect::demon) || wants (Effect::tiny) || wants (Effect::wide) || wants (Effect::harmony))
    {
        auto p = apart (x);
        if (a.way == Way::note)
        {
            p = onNote (p, a.note, a.seconds);
            m.root = a.note;
        }
        else if (performing)
        {
            const double usual = usualNote (p);
            std::vector<double> tone;
            for (auto& s : syllables)
            {
                std::vector<double> v;
                for (auto i = static_cast<size_t> (std::max (0.0, s.vowel / frame)); i < std::min (p.size(), static_cast<size_t> (s.vowelEnd / frame) + 1); ++i)
                    if (p.f0[i] > 0)
                        v.push_back (noteOf (p.f0[i]));
                tone.push_back (v.empty() ? 0 : middle (v) - usual);
            }
            // an "m" has a voice from its start, also where it wasn't found
            for (auto& s : syllables)
                if (s.hummed)
                {
                    const auto b = static_cast<size_t> (std::max (0.0, s.from / frame));
                    auto e = b;
                    while (e < p.size() && p.f0[e] <= 0 && e < b + 24)
                        ++e;
                    if (e > b && e < p.size() && p.f0[e] > 0)
                        for (auto i = b; i < e; ++i)
                        {
                            p.f0[i] = p.f0[e];
                            p.breath[i] = p.breath[e];
                        }
                }
            // (a t or a p begins with silence)
            const double top = *std::max_element (p.level.begin(), p.level.end());
            while (syllables[0].from + .02 < syllables[0].vowel && p.level[std::min (p.size() - 1, static_cast<size_t> (syllables[0].from / frame))] < top * .03)
                syllables[0].from += frame;
            m.plan = perform (syllables, a.feel, a.bpm, a.key, a.minor, usual, tone, a.take);
            p = performed (p, m.plan, a.feel, usual);
        }
        else if (a.way != Way::spoken)
            toTune (p, a.key, a.minor);
        double moved = a.pitch;
        if (wants (Effect::robot) && a.way == Way::spoken)
        {
            const double flat = hz (std::round (usualNote (p)));
            for (auto& f : p.f0)
                f = f > 0 ? flat : 0;
        }
        if (wants (Effect::demon))
        {
            resize (p, -4);
            moved -= a.way == Way::note ? 12 : 7;
        }
        if (wants (Effect::tiny))
        {
            resize (p, 5);
            moved += a.way == Way::note ? 12 : 7;
        }
        transpose (p, moved);
        if (m.root)
            m.root = juce::roundToInt (a.note + moved);
        if (wants (Effect::whisper))
        {
            for (size_t i = 0; i < p.size(); ++i)
            {
                p.f0[i] = 0;
                for (auto& c : p.colour[i])
                    c *= .25;
            }
            m.root.reset();
        }
        if (wants (Effect::wide))
            for (const double side : { -1.0, 1.0 })
            {
                auto q = p;
                transpose (q, side * .11);
                auto y = together (p);
                for (auto& v : y)
                    v *= .7;
                add (y, together (q), .6, side < 0 ? .011 : .019);
                sides.push_back (std::move (y));
            }
        else
        {
            x = together (p);
            if (wants (Effect::harmony))
            {
                // a third and a fifth above, as the key has them
                const double low = m.root ? *m.root : usualNote (p);
                const int own = inKey (low, a.key, a.minor);
                for (const auto& [up, late] : { std::pair { 4, .012 }, std::pair { 7, .02 } })
                {
                    auto q = p;
                    transpose (q, inKey (own + up - .4, a.key, a.minor) - own);
                    add (x, together (q), .5, late);
                }
            }
        }
    }
    if (sides.empty())
        sides.push_back (std::move (x));
    const auto longest = std::max_element (sides.begin(), sides.end(), [] (auto& l, auto& r) { return l.size() < r.size(); })->size();
    for (auto& s : sides) // (both sides end together)
        s.resize (longest, 0);
    if (wants (Effect::stutter))
    {
        // the first bit, four times at sixteenths
        const auto part = static_cast<size_t> (60 / std::clamp (a.bpm, 60.0, 220.0) / 4 * modelRate);
        for (auto& s : sides)
        {
            Sound y;
            for (int k = 0; k < 4; ++k)
                for (size_t i = 0; i < part; ++i)
                {
                    const double fade = std::min (1.0, static_cast<double> (part - i) / 120) * std::min (1.0, (static_cast<double> (i) + 1) / 48);
                    y.push_back (i < s.size() ? s[i] * fade : 0);
                }
            y.insert (y.end(), s.begin(), s.end());
            s = std::move (y);
        }
    }
    if (performing)
        for (auto& s : sides)
            for (size_t i = 0; i < std::min<size_t> (s.size(), 96); ++i)
                s[i] *= static_cast<double> (i) / 96;
    // one level for all of them, a little bite on top (the model is dull up there); the same for both sides
    double loud = 1e-9, peak = 1e-9;
    for (auto& s : sides)
    {
        if (wants (Effect::phone))
            for (auto f : { Filter::pass (420, true), Filter::pass (420, true), Filter::pass (3000, false), Filter::pass (3000, false) })
                f.run (s);
        if (wants (Effect::robot))
        {
            const auto was = s;
            for (size_t i = 180; i < s.size(); ++i)
                s[i] = was[i] * .8 + was[i - 180] * .55;
        }
        Filter::pass (90, true).run (s);
        Filter::shelf (4500, 4).run (s);
        const size_t n = std::min<size_t> (s.size(), modelRate / 4);
        double e = 0;
        for (size_t i = 0; i < s.size(); ++i)
        {
            e += s[i] * s[i];
            if (i >= n)
                e -= s[i - n] * s[i - n];
            if (i + 1 >= n)
                loud = std::max (loud, e / static_cast<double> (n));
        }
    }
    const double drive = wants (Effect::phone) ? 3 : wants (Effect::demon) ? 1.8 : performing ? 1.15 + .5 * std::clamp (a.feel.energy, 0.0, 1.0) : 1.1, level = .2 / std::sqrt (loud);
    for (auto& s : sides)
    {
        for (auto& v : s)
        {
            v = std::tanh (v * level * drive) / drive * (drive > 1.2 ? 1.25 : 1);
            peak = std::max (peak, std::abs (v));
        }
    }
    for (auto& s : sides)
    {
        for (auto& v : s)
            v *= std::min (1.0, .87 / peak);
        m.channels.push_back (resampled (s, m.sampleRate));
    }
    return m;
}

// --- the model -----------------------------------------------------------------------------------------------------
class Voices::Model
{
public:
    explicit Model (const juce::File& f) : folder (f) {}
    ~Model()
    {
        if (api == nullptr)
            return;
        if (session != nullptr)
            api->ReleaseSession (session);
        if (memory != nullptr)
            api->ReleaseMemoryInfo (memory);
        if (env != nullptr)
            api->ReleaseEnv (env);
    }

    String start() // what went wrong, or nothing
    {
        const auto path = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("onnxruntime.dll");
        if (! dll.open (path.getFullPathName()))
            return "The part that runs the voices (onnxruntime.dll) is missing. Installing Beatbench again puts it back.";
        const auto base = reinterpret_cast<const OrtApiBase* (ORT_API_CALL*)()> (dll.getFunction ("OrtGetApiBase"));
        api = base != nullptr ? base()->GetApi (ORT_API_VERSION) : nullptr;
        if (api == nullptr)
            return "The part that runs the voices (onnxruntime.dll) is another version. Installing Beatbench again puts it back.";
        OrtSessionOptions* o = nullptr;
        auto bad = check (api->CreateEnv (ORT_LOGGING_LEVEL_ERROR, "beatbench", &env));
        if (bad.isEmpty())
            bad = check (api->DisableTelemetryEvents (env)); // (this version has no way to send any; a later one might)
        if (bad.isEmpty())
            bad = check (api->CreateSessionOptions (&o));
        if (bad.isEmpty())
            bad = check (api->SetIntraOpNumThreads (o, std::clamp (juce::SystemStats::getNumPhysicalCpus() / 2, 1, 4)));
        if (bad.isEmpty())
            bad = check (api->AddSessionConfigEntry (o, "session.intra_op.allow_spinning", "0")); // (the beat needs the processor too)
        if (bad.isEmpty())
        {
            // The model works out how long each sound is, but doesn't tell. A model's file is a list of parts, and parts at
            // its end are added to the ones before: this one says "that is a result, too".
            juce::MemoryBlock file;
            if (! folder.getChildFile (modelName).loadFileAsData (file))
                bad = "The voices' file can't be read. Download the voices again.";
            const auto n = static_cast<char> (std::strlen (lengthsName));
            const char part[] { 0x3a, static_cast<char> (n + 4), 0x62, static_cast<char> (n + 2), 0x0a, n }; // (graph: output: name)
            file.append (part, sizeof (part));
            file.append (lengthsName, static_cast<size_t> (n));
            if (bad.isEmpty())
                bad = check (api->CreateSessionFromArray (env, file.getData(), file.getSize(), o, &session));
        }
        if (o != nullptr)
            api->ReleaseSessionOptions (o);
        if (bad.isEmpty())
            bad = check (api->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &memory));
        return bad;
    }

    String speak (const std::vector<int64_t>& sounds, const Singer& who, double speed, Sound& out, Sound& lengths)
    {
        juce::MemoryBlock voice;
        const auto f = folder.getChildFile (String (who.file) + ".bin");
        if (! f.loadFileAsData (voice) || voice.getSize() != static_cast<size_t> (singerBytes))
            return "The file of this voice can't be read. Download the voices again.";
        const size_t rowsHere = voice.getSize() / sizeof (float) / styleSize;
        std::vector<int64_t> ids { 0 };
        ids.insert (ids.end(), sounds.begin(), sounds.end());
        ids.push_back (0);
        auto* style = static_cast<float*> (voice.getData()) + std::min (rowsHere - 1, sounds.size()) * styleSize;
        float pace = static_cast<float> (speed);
        const int64_t idShape[] { 1, static_cast<int64_t> (ids.size()) }, styleShape[] { 1, styleSize }, one[] { 1 };
        OrtValue *in[3] {}, *result[2] {};
        auto bad = check (api->CreateTensorWithDataAsOrtValue (memory, ids.data(), ids.size() * sizeof (int64_t), idShape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &in[0]));
        if (bad.isEmpty())
            bad = check (api->CreateTensorWithDataAsOrtValue (memory, style, styleSize * sizeof (float), styleShape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[1]));
        if (bad.isEmpty())
            bad = check (api->CreateTensorWithDataAsOrtValue (memory, &pace, sizeof (float), one, 1, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in[2]));
        const char* const names[] { "input_ids", "style", "speed" };
        const char* const outs[] { "waveform", lengthsName };
        if (bad.isEmpty())
            bad = check (api->Run (session, nullptr, names, in, 3, outs, 2, result));
        for (auto [value, to] : { std::pair { result[0], &out }, { result[1], &lengths } })
        {
            OrtTensorTypeAndShapeInfo* info = nullptr;
            size_t n = 0;
            float* data = nullptr;
            if (bad.isEmpty())
                bad = check (api->GetTensorTypeAndShape (value, &info));
            if (bad.isEmpty())
                bad = check (api->GetTensorShapeElementCount (info, &n));
            if (bad.isEmpty())
                bad = check (api->GetTensorMutableData (value, reinterpret_cast<void**> (&data)));
            if (bad.isEmpty())
                to->assign (data, data + n);
            if (info != nullptr)
                api->ReleaseTensorTypeAndShapeInfo (info);
        }
        for (auto& l : lengths) // (counted in fortieths of a second)
            l /= 40;
        if (lengths.size() > 1) // (what is heard comes a little before that: 45 ms in 12 tries with four voices)
        {
            const double early = std::min (.045, lengths.front());
            lengths.front() -= early;
            lengths.back() += early;
        }
        for (auto* v : { in[0], in[1], in[2], result[0], result[1] })
            if (v != nullptr)
                api->ReleaseValue (v);
        return bad;
    }

private:
    String check (OrtStatus* s) const
    {
        if (s == nullptr)
            return {};
        const String why (juce::CharPointer_UTF8 (api->GetErrorMessage (s)));
        api->ReleaseStatus (s);
        return "The voices didn't start: " + why.substring (0, 200);
    }
    static constexpr const char* lengthsName = "/encoder/Clip_output_0";
    juce::File folder;
    juce::DynamicLibrary dll;
    const OrtApi* api = nullptr;
    OrtEnv* env = nullptr;
    OrtSession* session = nullptr;
    OrtMemoryInfo* memory = nullptr;
};

Voices::Voices (juce::File f) : folder (std::move (f)) {}
Voices::~Voices() = default;
void Voices::useFolder (const juce::File& f)
{
    sleep();
    folder = f;
}

juce::int64 Voices::downloadBytes() { return modelBytes + singerBytes * static_cast<juce::int64> (singers().size()); }

bool Voices::installed() const
{
    return folder.getChildFile (modelName).getSize() == modelBytes
        && std::all_of (singers().begin(), singers().end(), [this] (auto& s) { return folder.getChildFile (String (s.file) + ".bin").getSize() == singerBytes; });
}

juce::Result Voices::install (const std::atomic<bool>& stop, const std::function<void (double, const String&)>& progress)
{
    const auto all = static_cast<double> (downloadBytes());
    double before = 0;
    for (auto& s : singers())
    {
        const auto f = folder.getChildFile (String (s.file) + ".bin");
        const io::FileOffer o { String (place) + "voices/" + s.file + ".bin", s.sha256, singerBytes };
        if (f.getSize() != singerBytes)
            if (const auto r = io::download (o, f, stop, [&] (double p, bool) { progress ((before + p * singerBytes) / all, "Downloading"); }); r.failed())
                return r;
        before += singerBytes;
    }
    if (folder.getChildFile (modelName).getSize() != modelBytes)
        return io::download (modelOffer, folder.getChildFile (modelName), stop, [&] (double p, bool checking) { progress ((before + p * modelBytes) / all, checking ? "Checking" : "Downloading"); });
    return juce::Result::ok();
}

juce::Result Voices::remove()
{
    sleep();
    return ! folder.exists() || folder.deleteRecursively() ? juce::Result::ok() : juce::Result::fail ("Some of the voices' files couldn't be deleted from " + folder.getFullPathName() + ".");
}

void Voices::sleep()
{
    const std::scoped_lock g (lock);
    model = nullptr;
    spoken.clear();
    isAwake = false;
}

// Said the way a line is performed: "runnin'", and with more behind it when the song is hard.
static String loosened (const String& sounds, const Feel& feel)
{
    const String stress = String::charToString (0x2c8), ing = String::charToString (0x26a) + String::charToString (0x14b), in = String::charToString (0x26a) + "n";
    juce::StringArray out;
    for (auto w : juce::StringArray::fromTokens (sounds, " ", {}))
    {
        const auto bare = w.trimCharactersAtEnd (".,!?;:");
        if (feel.melodic < .6 && bare.endsWith (ing) && bare.length() > 4 && ! bare.endsWith (stress + ing) && bare.containsAnyOf (stress))
            w = bare.dropLastCharacters (2) + in + w.substring (bare.length());
        out.add (w);
    }
    auto s = out.joinIntoString (" ");
    if (feel.energy > .55 && s.endsWithChar ('.'))
        s = s.dropLastCharacters (1) + "!";
    return s;
}

Made Voices::make (const Ask& a)
{
    Made m;
    m.ask = a;
    const auto fail = [&m] (const String& why) { m.problem = why; return m; };
    auto said = Pronounce::shared().say (a.text, a.language);
    if (a.way == Way::song)
        said.sounds = loosened (said.sounds, a.feel);
    if (said.sounds.isEmpty())
        return fail ("Type a word or a sentence first.");
    const auto tokens = Pronounce::shared().tokens (said.sounds);
    if (tokens.size() > 400)
        return fail ("That's too long for one sound. Make it in two or three parts.");
    const int who = std::clamp (a.singer, 0, static_cast<int> (singers().size()) - 1);
    const double pace = std::clamp (a.speed * (a.way == Way::note ? .8 : a.way == Way::tune ? .85 : a.way == Way::song ? 1.05 - .15 * a.feel.melodic : 1), .4, 2.0); // (singing takes its time)
    const auto key = String (who) + " " + String (pace, 3) + " " + said.sounds;
    Sound speech;
    Spoken timing;
    timing.sounds = said.sounds;
    {
        const std::scoped_lock g (lock);
        const auto had = std::find_if (spoken.begin(), spoken.end(), [&key] (auto& s) { return s.key == key; });
        if (had != spoken.end())
        {
            speech = had->sound;
            timing.lengths = had->lengths;
        }
        else
        {
            if (model == nullptr)
            {
                if (! installed())
                    return fail ("The voices aren't downloaded yet.");
                auto fresh = std::make_unique<Model> (folder);
                if (const auto bad = fresh->start(); bad.isNotEmpty())
                    return fail (bad);
                model = std::move (fresh);
                isAwake = true;
            }
            if (const auto bad = model->speak (tokens, singers()[static_cast<size_t> (who)], pace, speech, timing.lengths); bad.isNotEmpty())
                return fail (bad);
            if (speech.size() < static_cast<size_t> (modelRate) * 8) // (32 of them: a few MB)
            {
                if (spoken.size() >= 32)
                    spoken.erase (spoken.begin());
                spoken.push_back ({ key, speech, timing.lengths });
            }
        }
    }
    m = shape (std::move (speech), a, timing);
    m.guessed = said.guessed;
    m.language = said.language;
    // called what it says
    auto name = juce::StringArray::fromTokens (a.text.replaceCharacters ("\r\n\t", "   "), true).joinIntoString (" ").trim().trimCharactersAtEnd (".,;:!?");
    if (name.length() > 32)
        name = name.substring (0, 32).upToLastOccurrenceOf (" ", false, false);
    m.name = name.substring (0, 1).toUpperCase() + name.substring (1);
    return m;
}

// --- in the background ---------------------------------------------------------------------------------------------
VoicesHome::VoicesHome() : voices (platform::getLocalDataDir().getChildFile ("voices")) { startTimer (5000); }

VoicesHome::~VoicesHome()
{
    halt = true;
    {
        const std::scoped_lock g (lock);
        quitting = true;
        queue.clear();
    }
    wake.notify_all();
    for (auto* t : { &loader, &worker })
        if (t->joinable())
            t->join();
}

String VoicesHome::doing() const
{
    const std::scoped_lock g (lock);
    return what;
}
String VoicesHome::problem() const
{
    const std::scoped_lock g (lock);
    return wrong;
}

void VoicesHome::download()
{
    if (loading.exchange (true))
        return;
    if (loader.joinable())
        loader.join();
    halt = false;
    done = 0;
    {
        const std::scoped_lock g (lock);
        what = "Downloading";
        wrong.clear();
    }
    loader = std::thread ([this]
    {
        const auto r = voices.install (halt, [this] (double p, const String& w)
        {
            done = p;
            const std::scoped_lock g (lock);
            what = w;
        });
        {
            const std::scoped_lock g (lock);
            wrong = r.failed() ? r.getErrorMessage() : String();
        }
        loading = false;
    });
}

void VoicesHome::make (const Ask& ask, std::function<void (const Made&)> made)
{
    ++waiting;
    {
        const std::scoped_lock g (lock);
        queue.emplace_back (ask, std::move (made));
    }
    work();
}

void VoicesHome::preview (const Ask& ask, std::function<void (const Made&)> made)
{
    {
        const std::scoped_lock g (lock);
        newest.emplace (ask, std::move (made));
    }
    work();
}

void VoicesHome::work()
{
    if (! worker.joinable())
        worker = std::thread ([this]
        {
            for (;;)
            {
                std::pair<Ask, std::function<void (const Made&)>> job;
                bool real = false;
                {
                    std::unique_lock l (lock);
                    wake.wait (l, [this] { return quitting || ! queue.empty() || newest; });
                    if (quitting)
                        return;
                    if (real = ! queue.empty(); real)
                    {
                        job = std::move (queue.front());
                        queue.erase (queue.begin());
                    }
                    else
                        job = *std::exchange (newest, std::nullopt);
                }
                auto result = std::make_shared<const Made> (voices.make (job.first));
                used = juce::Time::getMillisecondCounter();
                if (real)
                    --waiting;
                juce::MessageManager::callAsync ([result, f = std::move (job.second)] { f (*result); });
            }
        });
    wake.notify_one();
}

void VoicesHome::timerCallback()
{
    // five quiet minutes: its memory is better used otherwise
    if (voices.awake() && ! busy() && juce::Time::getMillisecondCounter() - used > 5 * 60 * 1000)
        voices.sleep();
}
} // namespace bb::voice
