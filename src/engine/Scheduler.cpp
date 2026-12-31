#include "engine/Scheduler.h"

#include "model/PatternMix.h"
#include "model/JsValue.h"
#include "model/Portamento.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <cmath>
#include <cstdint>

namespace bb::engine
{
namespace
{
using js::get;
using js::toNumber;
using js::truthy;

bool audible (const juce::var& ch, bool solo)
{
    return ! truthy (get (ch, "mute")) && (! solo || truthy (get (ch, "solo")));
}

// JavaScript ToInt32
std::int32_t toInt32 (double v)
{
    if (! std::isfinite (v))
        return 0;
    const double m = std::fmod (std::trunc (v), 4294967296.0);
    const auto u = static_cast<std::uint32_t> (static_cast<std::int64_t> (m < 0 ? m + 4294967296.0 : m));
    return static_cast<std::int32_t> (u);
}

// `x % 2` is truthy
bool odd (double x) { return std::fmod (x, 2.0) != 0.0; }

// `n.x ?? d` and `n.x || 0` for numbers
double orDefault (const juce::var& obj, const char* key, double d)
{
    const auto v = get (obj, key);
    return js::isNullish (v) ? d : toNumber (v);
}
double orZero (const juce::var& obj, const char* key)
{
    const auto v = get (obj, key);
    return truthy (v) ? toNumber (v) : 0.0;
}
} // namespace

Scheduler::Scheduler (const model::SoundCatalog& catalog) : sounds (catalog) {}

double Scheduler::hash (double a, double b)
{
    std::int32_t h = toInt32 (a * 374761393 + b * 668265263);
    h = static_cast<std::int32_t> (static_cast<std::uint32_t> (h ^ static_cast<std::int32_t> (static_cast<std::uint32_t> (h) >> 13))
                                   * 1274126177u); // Math.imul
    h ^= static_cast<std::int32_t> (static_cast<std::uint32_t> (h) >> 16);
    return static_cast<double> (static_cast<std::uint32_t> (h) % 1000) / 1000;
}

std::pair<double, double> Scheduler::grooveAt (const juce::var& p, double l, const juce::var& ch, int ci, const model::SoundCatalog& sounds)
{
    const auto g = get (p, "groove");
    const auto type = get (g, "type").toString();
    if (! truthy (g) || ! truthy (get (g, "type")) || type == "none")
        return { 0, 1 };
    const double a = orDefault (g, "amt", .5), q = std::fmod (l, 4.0);
    if (type == "shuffle")
        return { odd (l) ? a * .33 : 0, odd (l) ? 1 - .15 * a : 1 };
    if (type == "triplet")
        return { q == 2 ? a * .667 : odd (q) ? a * .333 : 0, q == 0 ? 1 : 1 - .1 * a };
    if (type == "laid")
        return { (std::fmod (l, 8.0) == 4 ? .14 : odd (l) ? .08 : .02) * a, q == 0 ? 1 : 1 - .12 * a };
    if (type == "push")
        return { q != 0 ? -.08 * a : 0, q != 0 ? 1 - .08 * a : 1 };
    if (type == "drunk")
    {
        const double r1 = hash (ci + 1, l + 1), r2 = hash (l + 7, ci + 3);
        const auto* info = sounds.find (get (ch, "type").toString());
        const juce::String cat = info != nullptr ? info->cat : juce::String();
        const bool snareLike = cat.contains ("Snares") || cat.contains ("Claps") || cat.contains ("Rims");
        const double bias = cat == "Kicks" ? -.04 : snareLike ? .1 : 0;
        return { ((r1 - .5) * .36 + bias) * a, 1 - .22 * a * r2 };
    }
    return { 0, 1 };
}

void Scheduler::setProject (const juce::var& project)
{
    S = project;
    solo = false;
    duckers.clear();
    const auto* channels = get (S, "channels").getArray();
    if (channels == nullptr)
        return;
    for (auto& c : *channels)
        solo = solo || truthy (get (c, "solo"));
    // duckMap: a channel's own duck setting (the automatic sidechain comes with its phase)
    for (auto& c : *channels)
    {
        const auto d = get (c, "duck");
        const auto src = get (d, "src");
        if (truthy (d) && truthy (src) && ! js::looseEquals (src, get (c, "id")) && audible (c, solo))
            duckers[src.toString()].push_back ({ get (c, "id").toString(), orDefault (d, "amt", .7), orDefault (d, "rel", .22) });
    }
    // the automatic sidechain: a rhythm of its own, or the trigger channels (when it is on and ducks something)
    ascSources.clear();
    ascRhythm.reset();
    const auto a = model::ascOf (S);
    if (truthy (get (a, "on")) && ! model::ascTargets (S, a).isEmpty())
    {
        ascRhythm = model::ascRhythm (S, a);
        if (! ascRhythm)
            for (auto& c : model::ascSources (S, a))
                ascSources.insert (get (c, "id").toString());
    }
}

void Scheduler::fire (const juce::var& p, double l, double t, double sd, ScheduleTarget& target, double left)
{
    const auto* channels = get (S, "channels").getArray();
    const auto data = get (p, "data");
    for (int ci = 0; ci < channels->size(); ++ci)
    {
        const auto& ch = channels->getReference (ci);
        const auto id = get (ch, "id").toString();
        const auto c = get (data, id);
        if (! truthy (c) || get (ch, "type").toString() == "vocal" || ! audible (ch, solo))
            continue;
        const auto place = get (ch, "place"); // (a pattern's own mix of a channel: it grooves as that channel)
        const auto [go, gv] = grooveAt (p, l, ch, js::isNullish (place) ? ci : static_cast<int> (toNumber (place)), sounds);
        const double tt = t + go * sd;
        bool hit = false;
        double hv = 0, ht = std::numeric_limits<double>::infinity();

        const auto t0 = tone.find (id);
        const auto toneNow = t0 == tone.end() ? std::optional<double>() : std::optional<double> (t0->second);

        // const v = +c.steps[l]: a missing index is undefined, NaN
        double v = std::numeric_limits<double>::quiet_NaN();
        if (const auto* steps = get (c, "steps").getArray(); steps != nullptr && l >= 0 && l == std::floor (l) && l < steps->size())
            v = toNumber (steps->getReference (static_cast<int> (l)));
        if (v != 0 && ! std::isnan (v))
        {
            target.trigger ({ id, tt, std::nullopt, sd * .9, std::min (1.0, v) * .95 * gv, 0, true, toneNow });
            hit = true;
            hv = std::min (1.0, v) * gv;
            ht = tt;
        }
        if (const auto* notes = get (c, "notes").getArray())
        {
            const double glide = model::glideOf (ch, sounds);
            std::optional<model::GlideLine> line; // (made when a note starts here)
            for (auto& n : *notes)
            {
                const double s = toNumber (n, "s");
                if (s >= l && s < l + 1)
                {
                    NoteTrigger trig { id, tt + (s - l) * sd, toNumber (n, "p"), toNumber (n, "l") * sd * .98,
                                       orDefault (n, "v", .8) * gv, orZero (n, "b"), false, toneNow };
                    if (glide > 0)
                    {
                        if (! line)
                            line.emplace (*notes, std::min (l + left, toNumber (p, "len")));
                        const auto f = line->from (s, *trig.pitch);
                        if (! f.plays)
                            continue; // one note at a time
                        NoteTrigger::Glide g;
                        g.seconds = model::glideWithin (glide, ((f.returns.empty() ? f.until : f.returns.front().at) - s) * sd);
                        g.legato = model::glideLegato (ch, sounds);
                        g.always = model::glideAlways (ch);
                        g.hold = (f.cover - s) * sd * .98;
                        g.last = f.last;
                        const auto grooveType = get (get (p, "groove"), "type").toString();
                        g.slack = f.last ? 0 : (toNumber (S, "swing") * .5 + (grooveType.isEmpty() || grooveType == "none" ? 0 : .7)) * sd;
                        g.own = (f.until - s) * sd * .98;
                        for (size_t i = 0; i < f.returns.size(); ++i)
                        {
                            const auto& r = f.returns[i];
                            g.returns.push_back ({ (r.at - s) * sd, r.pitch, model::glideWithin (glide, ((i + 1 < f.returns.size() ? f.returns[i + 1].at : f.until) - r.at) * sd) });
                        }
                        trig.glide = std::move (g);
                    }
                    target.trigger (trig);
                    hit = true;
                    hv = std::max (hv, orDefault (n, "v", .8) * gv);
                    ht = std::min (ht, tt + (s - l) * sd);
                }
            }
        }
        if (hit)
            if (const auto it = duckers.find (model::channelOfStrip (id)); it != duckers.end())
                for (auto& d : it->second)
                    target.duck (d.channelId, tt, d.amount, d.release);
        if (hit && ascSources.count (id) != 0)
            target.ascHit (ht, hv, false);
    }
}

void Scheduler::applyAuto (const juce::var& a, double v, double t, ScheduleTarget& target)
{
    const auto k = get (a, "k").toString();
    if (k.startsWith ("plug:"))
    {
        // plug:<slot>:<index>
        target.pluginParam (get (a, "ch").toString(), k.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (":", false, false),
                            k.fromLastOccurrenceOf (":", false, false).getIntValue(), juce::jlimit (0.0, 1.0, v), t);
        return;
    }
    const auto [lo, hi] = model::paramRange (k);
    const double val = lo + v * (hi - lo);
    using P = ScheduleTarget::Param;
    if (get (a, "ch").toString() == "g")
    {
        if (k == "master")
            target.setParam ("g", P::master, val, t, .02);
        else if (k == "ascamt")
            target.setParam ("g", P::ascamt, val, t, .02);
        return;
    }
    const auto ch = model::chan (S, get (a, "ch"));
    if (! truthy (ch))
        return;
    const auto id = get (ch, "id").toString();
    if (k == "vol") target.setParam (id, P::out, audible (ch, solo) ? val * val : 0, t, .02);
    else if (k == "pan") target.setParam (id, P::pan, val, t, .02);
    else if (k == "rev") target.setParam (id, P::rs, val, t, .02);
    else if (k == "dly") target.setParam (id, P::ds, val * .8, t, .02);
    else if (k == "eq0") target.setParam (id, P::lo, val, t, .02);
    else if (k == "eq1") target.setParam (id, P::mid, val, t, .02);
    else if (k == "eq2") target.setParam (id, P::hi, val, t, .02);
    else if (k == "wid") target.setParam (id, P::hz, val * .014, t, .02);
    else if (k == "drv") target.setDrive (id, val);
    else if (k == "tone") tone[id] = val;
}

void Scheduler::stepSong (double pos, double nextT, double sd, ScheduleTarget& target)
{
    const double t = nextT + (odd (pos) ? toNumber (S, "swing") * sd * .5 : 0);
    if (const auto* autos = get (S, "autos").getArray())
        for (auto& a : *autos)
            if (const auto v = model::autoAt (a, pos))
                applyAuto (a, *v, nextT, target);

    const auto tracks = get (S, "tracks");
    if (const auto* clips = get (S, "clips").getArray())
        for (auto& k : *clips)
        {
            const double ti = toNumber (k, "t"); // S.tracks[k.t]: undefined unless a valid index
            const auto track = ti >= 0 && ti == std::floor (ti) && ti < tracks.size() ? tracks[static_cast<int> (ti)] : juce::var();
            if (truthy (track) && truthy (get (track, "mute")))
                continue;
            if (truthy (get (k, "a")))
            {
                target.audioClip (k, pos, nextT, sd);
                continue;
            }
            const auto p = model::pat (S, get (k, "p"));
            if (! truthy (p))
                continue;
            const double l = pos - toNumber (k, "s");
            if (l >= 0 && l < model::clipLen (S, k))
                fire (p, std::fmod (orZero (k, "off") + l, toNumber (p, "len")), t, sd, target, model::clipLen (S, k) - l);
        }
    if (ascRhythm)
        if (const double v = (*ascRhythm)[static_cast<size_t> (std::fmod (pos, 16))]; v != 0)
            target.ascHit (t, v, true);
}

void Scheduler::stepPattern (const juce::var& p, double l, double nextT, double sd, ScheduleTarget& target)
{
    fire (p, l, nextT + (odd (l) ? toNumber (S, "swing") * sd * .5 : 0), sd, target);
    if (ascRhythm)
        if (const double v = (*ascRhythm)[static_cast<size_t> (std::fmod (l, 16))]; v != 0)
            target.ascHit (nextT + (odd (l) ? toNumber (S, "swing") * sd * .5 : 0), v, true);
}

Scheduler::Range Scheduler::renderRange (const juce::String& what, int repeats) const
{
    if (what == "pattern")
        return { 0, toNumber (model::curPat (S), "len") * repeats };
    const auto loop = get (S, "loop");
    if (what == "loop" && truthy (loop))
        return { toNumber (loop, "a"), toNumber (loop, "b") };
    return { 0, model::songLen (S) };
}

void Scheduler::scheduleRender (const juce::String& what, int repeats, ScheduleTarget& target, double lead)
{
    reset();
    const double sd = model::stepSec (S);
    const auto range = renderRange (what, repeats);
    const auto p = model::curPat (S);
    const double patLen = toNumber (p, "len");
    for (double i = range.a; i < range.b; ++i)
    {
        const double t = lead + (i - range.a) * sd;
        if (what == "pattern")
            stepPattern (p, std::fmod (i, patLen), t, sd, target);
        else
            stepSong (i, t, sd, target);
    }
}

// ---------------------------------------------------------------------------
double Transport::loopLen (const juce::var& S)
{
    return get (S, "mode").toString() == "song" ? model::songLen (S) : toNumber (model::curPat (S), "len");
}

void Transport::start (Scheduler& scheduler, double now, double at)
{
    const auto& S = scheduler.project();
    playing = true;
    const bool song = get (S, "mode").toString() == "song";
    pos = song ? std::min (toNumber (S, "start") * 16, loopLen (S) - 1) : 0;
    const auto lp = get (S, "loop");
    if (song && truthy (lp) && (pos < toNumber (lp, "a") || pos >= toNumber (lp, "b")))
        pos = toNumber (lp, "a");
    nextT = std::max (now + .05, at);
    first = pos;
    wrapped = false;
}

SongTime Transport::at (const juce::var& S, double t) const
{
    const double sd = std::max (1e-6, model::stepSec (S));
    SongTime s;
    s.bpm = 15 / sd;
    s.playing = playing && ! isHeld();
    const auto lp = get (S, "mode").toString() == "song" ? get (S, "loop") : juce::var();
    s.from = truthy (lp) ? toNumber (lp, "a") : 0;
    s.to = truthy (lp) ? toNumber (lp, "b") : loopLen (S);
    s.first = first;
    s.wrapped = wrapped;
    // (the next step is scheduled a little ahead; one more than the last is the first again)
    s.step = isHeld() ? pos : pos - (nextT - t) / sd;
    if (wrapped && s.to > s.from && s.step < s.from)
        s.step += s.to - s.from;
    return s;
}

void Transport::seek (Scheduler& scheduler, double s, double now)
{
    if (! playing)
        return;
    const double sd = model::stepSec (scheduler.project()), L = loopLen (scheduler.project());
    s = std::clamp (s, 0.0, std::max (0.0, L - .001));
    const double k = std::ceil (s - 1e-6);
    pos = k;
    nextT = now + .03 + (k - s) * sd;
    first = s;
    wrapped = false;
}

void Transport::tick (Scheduler& scheduler, double now, double ahead, ScheduleTarget& target)
{
    if (! playing)
        return;
    const auto& S = scheduler.project();
    const double sd = model::stepSec (S);
    while (nextT < now + ahead)
    {
        const bool song = get (S, "mode").toString() == "song";
        const auto lp = song ? get (S, "loop") : juce::var();
        if (truthy (lp) ? pos >= toNumber (lp, "b") : pos >= loopLen (S))
        {
            pos = truthy (lp) ? toNumber (lp, "a") : 0;
            wrapped = true;
        }
        if (metronome && std::fmod (pos, 4) == 0)
            target.click (nextT, std::fmod (pos, 16) == 0 && metroAccent);
        if (song)
            scheduler.stepSong (pos, nextT, sd, target);
        else
            scheduler.stepPattern (model::curPat (S), pos, nextT, sd, target);
        nextT += sd;
        ++pos;
    }
}
} // namespace bb::engine
