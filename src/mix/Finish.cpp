#include "mix/Finish.h"
#include "model/PatternMix.h"

#include "dsp/MasterStage.h"
#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace bb::mix
{
using juce::String;
using Meter = dsp::LoudnessMeter;
namespace
{
constexpr size_t bandCount = Meter::bandCount;
double dbPower (double db) { return std::pow (10.0, db / 10); }
double powerDb (double p) { return 10 * std::log10 (std::max (p, 1e-12)); }
double num (const juce::var& o, const char* k, double d = 0)
{
    const auto v = js::get (o, k);
    const double x = js::isNullish (v) ? d : js::toNumber (v);
    return std::isfinite (x) ? x : d;
}

enum class Role { kick, snare, hat, openHat, perc, cymbal, sub, bass, lead, chords, pad, vocal, chop, effect, other };
bool low (Role r) { return r == Role::kick || r == Role::sub || r == Role::bass; }
bool melodic (Role r) { return r == Role::lead || r == Role::chords || r == Role::pad || r == Role::chop || r == Role::other; }

Role roleOf (const juce::var& ch, const Meter& m)
{
    const auto type = js::get (ch, "type").toString();
    if (type == "vocal")
        return Role::vocal;
    if (type.containsIgnoreCase ("logdrum") || js::get (ch, "name").toString().containsIgnoreCase ("log drum"))
        return Role::bass; // (percussion that plays the bass line)
    static const std::map<String, Role> cats {
        { "Kicks", Role::kick }, { "Snares", Role::snare }, { "Claps", Role::snare }, { "Hats", Role::hat }, { "Open Hats", Role::openHat }, { "Percussion", Role::perc }, { "Toms", Role::perc },
        { "Rims & Snaps", Role::perc }, { "Cymbals", Role::cymbal }, { "808s", Role::sub }, { "Bass", Role::bass }, { "Leads", Role::lead }, { "Plucks", Role::lead }, { "Mallets & Bells", Role::lead },
        { "Pads", Role::pad }, { "Keys", Role::chords }, { "Chords & Stabs", Role::chords }, { "Strings & Brass", Role::chords }, { "Vox", Role::chop }, { "Vocal Chops", Role::chop }, { "Vocal Words", Role::chop },
        { "FX", Role::effect } };
    if (const auto* s = model::SoundCatalog::builtIn().find (type))
        if (const auto it = cats.find (s->cat); it != cats.end())
            return it->second;
    // a sample or a plug-in: by its name, else by what it sounds like
    const auto n = js::get (ch, "name").toString().toLowerCase();
    const std::pair<const char*, Role> names[] { { "kick", Role::kick }, { "snare", Role::snare }, { "clap", Role::snare }, { "open h", Role::openHat }, { "hat", Role::hat }, { "808", Role::sub }, { "sub", Role::sub },
                                                 { "bass", Role::bass }, { "crash", Role::cymbal }, { "ride", Role::cymbal }, { "perc", Role::perc }, { "shaker", Role::perc }, { "rim", Role::perc }, { "tom", Role::perc },
                                                 { "pad", Role::pad }, { "chord", Role::chords }, { "piano", Role::chords }, { "keys", Role::chords }, { "vox", Role::chop }, { "vocal", Role::vocal }, { "riser", Role::effect },
                                                 { "fx", Role::effect }, { "lead", Role::lead }, { "pluck", Role::lead }, { "bell", Role::lead } };
    for (auto& [w, r] : names)
        if (n.contains (w))
            return r;
    const auto b = m.bands();
    const double deep = dbPower (b[0]) + dbPower (b[1]) + dbPower (b[2]), top = dbPower (b[8]) + dbPower (b[9]);
    return deep > .7 ? Role::bass : top > .5 ? Role::hat : Role::other;
}

// how loud each part usually is while it plays, against the whole (dB): where a mix starts from
double levelOf (Role r, const String& g)
{
    const bool deep = juce::StringArray { "trap", "drill", "phonk", "jersey club" }.contains (g);
    const bool club = juce::StringArray { "house", "techno", "trance", "disco", "uk garage", "amapiano" }.contains (g);
    const bool soft = juce::StringArray { "lofi", "rnb", "jazz", "bossa nova", "ambient", "cinematic" }.contains (g);
    switch (r)
    {
        case Role::kick: return club ? -5.5 : deep ? -8 : soft ? -9 : -7;
        case Role::snare: return deep ? -8 : soft ? -11 : club ? -10 : -8.5;
        case Role::hat: return soft ? -20 : club ? -17 : -17.5;
        case Role::openHat: return soft ? -21 : club ? -16.5 : -19;
        case Role::perc: return -17.5;
        case Role::cymbal: return -19;
        case Role::sub: return deep ? -6 : -8;
        case Role::bass: return club ? -8.5 : -8;
        case Role::lead: return deep ? -10 : -8.5;
        case Role::chords: return soft ? -8.5 : -11;
        case Role::pad: return soft ? -12 : -14;
        case Role::vocal: return -4.5;
        case Role::chop: return -11;
        case Role::effect: return -18;
        case Role::other: break;
    }
    return -11;
}

String listed (const juce::StringArray& a)
{
    return a.size() < 2 ? a.joinIntoString ({}) : a.joinIntoString (", ", 0, a.size() - 1) + " and " + a[a.size() - 1];
}
} // namespace

String loudnessText (double lufs) { return String (lufs, 1) + " LUFS"; }

Sound measure (const std::vector<float>& left, const std::vector<float>& right, double sampleRate, const std::atomic<bool>* stop, bool truePeaks)
{
    Meter m (sampleRate, truePeaks);
    const size_t n = std::min (left.size(), right.size());
    for (size_t i = 0; i < n && ! (stop != nullptr && *stop); i += 65536)
        m.add (left.data() + i, right.data() + i, static_cast<int> (std::min<size_t> (65536, n - i)));
    return { m.integrated(), m.truePeakDb(), m.sideShare(), m.bands() };
}

std::array<double, bandCount> usualTone (const String& g)
{
    //                                   31   63  125  250  500   1k   2k    4k    8k   16k
    std::array<double, bandCount> t { -10, -1,   0,  -3,  -4.5, -6.5, -9, -11.5, -14.5, -21 };
    const auto add = [&t] (std::array<double, bandCount> d) { for (size_t i = 0; i < t.size(); ++i) t[i] += d[i]; };
    if (juce::StringArray { "trap", "drill", "phonk", "jersey club", "dubstep" }.contains (g))
        add ({ 4, 3.5, 1, -1, -1, 0, 0, 0, .5, .5 });
    else if (juce::StringArray { "house", "techno", "trance", "dnb", "uk garage", "amapiano" }.contains (g))
        add ({ 2, 2.5, .5, -1, -.5, 0, 0, .5, 1, 1 });
    else if (juce::StringArray { "lofi", "jazz", "bossa nova" }.contains (g))
        add ({ -2, -1, .5, 1, 1, .5, -1, -2.5, -4, -6 });
    else if (juce::StringArray { "rock", "metal", "country" }.contains (g))
        add ({ -5, -2.5, 0, 0, .5, 1, 1.5, 1.5, 0, 0 });
    return t;
}

String genreOf (const juce::var& S)
{
    const double bpm = num (S, "bpm", 120);
    bool deep = false, bass = false, cow = false, brk = false;
    int kicksOnBeat = 0, kicks = 0;
    const auto pat = model::curPat (S);
    if (const auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
        {
            const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString());
            const auto cat = s != nullptr ? s->cat : String();
            deep = deep || cat == "808s" || js::get (c, "name").toString().contains ("808");
            bass = bass || cat == "Bass";
            cow = cow || js::get (c, "type").toString().contains ("cowbell");
            if (cat == "Kicks")
                if (const auto* st = js::get (js::get (js::get (pat, "data"), js::get (c, "id").toString()), "steps").getArray())
                    for (int i = 0; i < std::min (16, st->size()); ++i)
                        if (js::truthy ((*st)[i]))
                        {
                            ++kicks;
                            kicksOnBeat += i % 4 == 0 ? 1 : 0;
                        }
        }
    brk = bpm >= 160 && bass;
    const bool four = kicksOnBeat >= 4;
    if (cow && deep)
        return "phonk";
    if (four && bpm >= 108 && bpm <= 134)
        return bpm > 130 ? "techno" : "house";
    if (four && bpm > 134 && bpm <= 150)
        return "trance";
    if (brk)
        return "dnb";
    if (deep)
        return bpm >= 138 && bpm <= 146 ? "drill" : "trap";
    if (bpm <= 92 && kicks > 0)
        return "lofi";
    return {};
}

void apply (juce::var& S, const juce::var& changes)
{
    if (const auto* list = js::get (changes, "channels").getArray())
        for (auto& c : *list)
        {
            auto ch = model::mixOf (S, js::get (c, "id").toString());
            if (! js::truthy (ch))
                continue;
            if (auto* o = js::get (c, "set").getDynamicObject())
                for (auto& p : o->getProperties())
                    js::set (ch, p.name, js::deepCopy (p.value));
        }
    if (auto* o = js::get (changes, "song").getDynamicObject())
        for (auto& p : o->getProperties())
            js::set (S, p.name, js::deepCopy (p.value));
}

juce::var current (const juce::var& S, const juce::var& changes)
{
    const auto same = [] (const juce::var& from, const juce::var& like)
    {
        auto out = js::obj ({});
        if (auto* o = like.getDynamicObject())
            for (auto& p : o->getProperties())
                js::set (out, p.name, js::deepCopy (js::get (from, p.name)));
        return out;
    };
    juce::Array<juce::var> list;
    if (const auto* l = js::get (changes, "channels").getArray())
        for (auto& c : *l)
            if (const auto ch = model::mixOf (S, js::get (c, "id").toString()); js::truthy (ch))
                list.add (js::obj ({ { "id", js::get (c, "id") }, { "set", same (ch, js::get (c, "set")) } }));
    return js::obj ({ { "channels", list }, { "song", same (S, js::get (changes, "song")) } });
}

bool isApplied (const juce::var& S, const juce::var& changes)
{
    return juce::JSON::toString (current (S, changes), true) == juce::JSON::toString (js::deepCopy (changes), true);
}

Result finish (const juce::var& project, const Goal& goal, std::shared_ptr<const engine::PluginVoices> plugins, std::shared_ptr<const engine::FxChains> fx, const std::atomic<bool>* stop,
               const std::function<void (double, const String&)>& progress)
{
    Result out;
    auto S = model::forEngine (js::deepCopy (project)); // (a channel's own mix in a pattern is balanced as a channel)
    const auto stopped = [stop] { return stop != nullptr && *stop; };
    const auto say = [&progress] (double x, const String& s) { if (progress) progress (x, s); };
    const auto genre = goal.genre.isNotEmpty() ? goal.genre : genreOf (S);
    juce::Array<juce::var> changed, were;
    auto song = js::obj ({}), songWas = js::obj ({});
    const auto moves = [&S] (const String& id, const String& key) // an automation lane has it in hand
    {
        if (const auto* a = js::get (S, "autos").getArray())
            for (auto& l : *a)
                if (js::get (l, "ch").toString() == id && js::get (l, "k").toString() == key)
                    return true;
        return false;
    };
    bool empty = true;
    if (const auto* pl = js::get (S, "clips").getArray())
        empty = pl->isEmpty();
    // (a beat that isn't arranged yet: its pattern, played a few times)
    const String what = js::get (S, "mode").toString() == "pattern" || empty ? "pattern" : "song";
    const auto render = [&] (const juce::var& P, bool raw, std::map<String, std::unique_ptr<Meter>>* probes, double from, double to, const String& words)
    {
        engine::SongRenderOptions o;
        o.what = what;
        o.repeats = what == "pattern" ? 4 : 1;
        o.sampleRate = renderRate;
        o.tail = false;
        o.rawMaster = raw;
        o.probes = probes;
        o.plugins = plugins;
        o.fx = fx;
        o.stop = stop;
        // (the plug-ins start from silence each time)
        if (plugins != nullptr)
            for (auto& [id, v] : *plugins)
                v->reset();
        if (fx != nullptr)
            for (auto& [id, ch] : *fx)
                for (auto& s : ch.slots)
                    s->reset();
        o.onProgress = [&, from, to, words] (double x) { say (from + (to - from) * x, words); };
        return engine::renderSong (P, o);
    };

    // ---- the balance: how loud each channel really is where it plays
    std::map<String, std::unique_ptr<Meter>> heard;
    auto r = render (S, false, &heard, 0, goal.balance ? .4 : .3, "Listening to every channel...");
    if (stopped())
        return out;
    out.before = measure (r.left, r.right, renderRate, stop);
    if (! out.before.valid())
    {
        out.problem = "There is nothing to hear yet. Make a beat first, then come back.";
        return out;
    }
    if (goal.balance)
    {
        struct Part { juce::var ch; String id, name; Role role; double is, want, vol; const Meter* m; };
        std::vector<Part> parts;
        juce::var kick;
        double kickAt = -100;
        if (const auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
            {
                const auto id = js::get (c, "id").toString();
                const auto it = heard.find (id);
                if (it == heard.end())
                    continue;
                const double is = it->second->integrated();
                if (is < -65)
                    continue; // silent, or muted
                const auto role = roleOf (c, *it->second);
                parts.push_back ({ c, id, js::get (c, "name").toString(), role, is, levelOf (role, genre), num (c, "vol", .8), it->second.get() });
                if (role == Role::kick && is > kickAt)
                {
                    kickAt = is;
                    kick = c;
                }
            }
        // two of a kind share a place
        std::map<Role, int> count;
        std::set<String> counted;
        for (auto& p : parts)
            if (counted.insert (model::channelOfStrip (p.id)).second)
                ++count[p.role];
        for (auto& p : parts)
            if (const int n = count[p.role]; n > 1)
                p.want -= std::min (4.0, 10 * std::log10 (static_cast<double> (n)) * .8);
        // so loud together that the master's compressor works a little, with room for every fader
        double all = 0;
        for (auto& p : parts)
            all += dbPower (p.want) * std::max (.15, p.m->playing());
        double shift = -15 - powerDb (all);
        for (auto& p : parts)
            if (! moves (p.id, "vol"))
                shift = std::min (shift, p.is - 40 * std::log10 (std::max (.05, p.vol)) - p.want); // vol 1 at most (vol * vol is the gain)
        juce::StringArray up, down, thin, dry, air;
        int side = 0;
        for (auto& p : parts)
        {
            auto set = js::obj ({}), was = js::obj ({});
            const auto put = [&] (const char* k, const juce::var& v)
            {
                js::set (was, k, js::deepCopy (js::get (p.ch, k)));
                js::set (set, k, v);
            };
            if (! moves (p.id, "vol"))
            {
                const double d = std::clamp (p.want + shift - p.is, -18.0, 18.0), vol = std::clamp (p.vol * std::pow (10.0, d / 40), .05, 1.0);
                if (std::abs (vol - p.vol) > .01)
                    put ("vol", std::round (vol * 100) / 100);
            }
            const auto b = p.m->bands();
            const double deep = dbPower (b[0]) + dbPower (b[1]) + dbPower (b[2]) * .7, top = dbPower (b[7]) + dbPower (b[8]) + dbPower (b[9]);
            const auto eq = js::get (p.ch, "eq");
            double e[3] { js::toNumber (eq[0]), js::toNumber (eq[1]), js::toNumber (eq[2]) };
            const double e0 = e[0], e2 = e[2];
            if (! low (p.role) && p.role != Role::perc && deep > .06) // bass that belongs to the kick and the bass line
                e[0] = std::min (e[0], deep > .35 ? -9.0 : deep > .15 ? -6.0 : -4.0);
            if ((p.role == Role::lead || p.role == Role::vocal) && top < .004 && genre != "lofi")
                e[2] = std::max (e[2], 3.0);
            if ((e[0] != e0 || e[2] != e2) && eq.size() >= 3)
            {
                put ("eq", juce::Array<juce::var> { e[0], e[1], e[2] });
                if (e[0] != e0)
                    thin.addIfNotAlreadyThere (p.name);
                if (e[2] != e2)
                    air.addIfNotAlreadyThere (p.name);
            }
            if (low (p.role))
            {
                bool d = false;
                for (const char* k : { "rev", "wid", "pan" })
                    if (std::abs (num (p.ch, k)) > .02 && ! moves (p.id, k))
                    {
                        put (k, 0.0);
                        d = true;
                    }
                if (d)
                    dry.addIfNotAlreadyThere (p.name);
            }
            else
            {
                // a place of its own, where the user hasn't given it one
                if (std::abs (num (p.ch, "pan")) < .01 && ! moves (p.id, "pan"))
                {
                    const double w = p.role == Role::hat ? .15 : p.role == Role::openHat ? -.15 : p.role == Role::perc ? (side++ % 2 == 0 ? -.3 : .3) : 0;
                    if (w != 0)
                        put ("pan", w);
                }
                const double wide = p.role == Role::pad ? .45 : p.role == Role::chords ? .3 : p.role == Role::chop ? .3 : 0, room = p.role == Role::pad ? .28 : melodic (p.role) ? .16 : p.role == Role::snare ? .06 : 0;
                if (num (p.ch, "wid") < wide - .01 && ! moves (p.id, "wid"))
                    put ("wid", wide);
                if (num (p.ch, "rev") < room - .01 && ! moves (p.id, "rev"))
                    put ("rev", room);
            }
            if (! set.getDynamicObject()->getProperties().isEmpty())
            {
                changed.add (js::obj ({ { "id", p.id }, { "set", set } }));
                were.add (js::obj ({ { "id", p.id }, { "set", was } }));
            }
        }
        // what moved against the rest
        {
            double mean = 0;
            int n = 0;
            for (auto& p : parts)
                if (! moves (p.id, "vol"))
                {
                    mean += p.want - p.is;
                    ++n;
                }
            mean /= std::max (1, n);
            for (auto& p : parts)
                if (! moves (p.id, "vol"))
                {
                    if (p.want - p.is - mean > 2)
                        up.addIfNotAlreadyThere (p.name);
                    else if (p.want - p.is - mean < -2)
                        down.addIfNotAlreadyThere (p.name);
                }
        }
        // the bass makes room for the kick, unless it already does
        juce::StringArray ducked;
        if (js::truthy (kick) && ! js::truthy (js::get (model::ascOf (S), "on")))
            for (auto& p : parts)
                if ((p.role == Role::sub || p.role == Role::bass) && ! js::truthy (js::get (js::get (p.ch, "duck"), "src")))
                {
                    const auto d = js::obj ({ { "src", js::get (kick, "id") }, { "amt", p.role == Role::sub ? .35 : .45 }, { "rel", .12 } });
                    bool there = false;
                    for (int i = 0; i < changed.size(); ++i)
                        if (js::get (changed[i], "id").toString() == p.id)
                        {
                            js::set (js::get (changed[i], "set"), "duck", d);
                            js::set (js::get (were[i], "set"), "duck", js::deepCopy (js::get (p.ch, "duck")));
                            there = true;
                        }
                    if (! there)
                    {
                        changed.add (js::obj ({ { "id", p.id }, { "set", js::obj ({ { "duck", d } }) } }));
                        were.add (js::obj ({ { "id", p.id }, { "set", js::obj ({ { "duck", js::deepCopy (js::get (p.ch, "duck")) } }) } }));
                    }
                    ducked.addIfNotAlreadyThere (p.name);
                }
        if (! up.isEmpty())
            out.said.add ("Brought forward: " + listed (up));
        if (! down.isEmpty())
            out.said.add ("Moved back: " + listed (down));
        if (! thin.isEmpty())
            out.said.add ("Took the bass out of " + listed (thin) + ", so the low end stays clear");
        if (! air.isEmpty())
            out.said.add ("Opened up the top of " + listed (air));
        if (! dry.isEmpty())
            out.said.add ("Kept " + listed (dry) + " dry and in the middle");
        if (! ducked.isEmpty())
            out.said.add (listed (ducked) + (ducked.size() == 1 ? " dips" : " dip") + " when the kick hits");
        apply (S, js::obj ({ { "channels", changed } }));
        if (up.isEmpty() && down.isEmpty())
            out.said.add ("The volumes were already well balanced");
    }

    // ---- the master: tone and loudness
    if (goal.master)
    {
        for (const char* k : { "finish", "master", "clip" })
            js::set (songWas, k, js::deepCopy (js::get (S, k)));
        const bool fades = moves ("g", "master");
        if (! fades)
            js::set (song, "master", 1.0); // (the finish keeps it under the ceiling)
        js::set (song, "clip", js::obj ({ { "mode", "off" }, { "drive", num (js::get (S, "clip"), "drive", .3) } }));
        js::set (S, "finish", juce::var());
        apply (S, js::obj ({ { "song", song } }));
        r = render (S, true, nullptr, .4, .75, "Listening to the whole mix...");
        if (stopped())
            return out;
        const auto mix = measure (r.left, r.right, renderRate, stop);
        // the tone: part of the way to what finished songs have, and never far
        const auto want = goal.like ? goal.like->bands : usualTone (genre);
        const double most = goal.like ? 6 : 4, share = goal.like ? .8 : .6;
        double level = 0;
        for (size_t b = 3; b <= 7; ++b)
            level += (want[b] - mix.bands[b]) / 5;
        const auto off = [&] (size_t b) { return std::clamp (want[b] - mix.bands[b] - level, -12.0, 12.0); };
        dsp::MasterStage::Settings m;
        const double zones[4] { (off (1) + off (2)) / 2, (off (3) + off (4)) / 2, (off (6) + off (7)) / 2, (off (8) + off (9) * .5) / 1.5 };
        // (drums on their own have no mids to compare with: their tone is left alone)
        const double music = powerDb (dbPower (mix.bands[4]) + dbPower (mix.bands[5]) + dbPower (mix.bands[6]));
        const bool full = music > -16;
        for (size_t i = 0; i < 4 && full; ++i)
            if (std::abs (zones[i]) > 1)
                m.eq[i] = std::round (std::clamp (zones[i] * share, -most, most) * 10) / 10;
        // the loudness: tried on the loudest stretch until it fits, backing off where louder would only squash it
        const double target = std::clamp (goal.like && goal.like->valid() ? goal.like->lufs : goal.lufs, -20.0, -6.0);
        size_t from = 0, length = r.left.size();
        if (const auto part = static_cast<size_t> (renderRate * 24); length > part * 3 / 2)
        {
            double e = 0, best = -1;
            const size_t hop = static_cast<size_t> (renderRate / 2), blocks = length / hop, wide = part / hop;
            std::vector<double> p (blocks);
            for (size_t i = 0; i < blocks * hop; ++i)
                p[i / hop] += static_cast<double> (r.left[i]) * r.left[i] + static_cast<double> (r.right[i]) * r.right[i];
            for (size_t i = 0; i < blocks; ++i)
            {
                e += p[i] - (i >= wide ? p[i - wide] : 0);
                if (i + 1 >= wide && e > best)
                {
                    best = e;
                    from = (i + 1 - wide) * hop;
                }
            }
            length = part;
        }
        const auto through = [&r] (const dsp::MasterStage::Settings& s, size_t a, size_t n, bool peaks)
        {
            dsp::MasterStage stage;
            stage.set (s);
            stage.prepare (renderRate);
            Meter meter (renderRate, peaks);
            std::vector<float> l (dsp::quantum), rr (dsp::quantum);
            for (size_t i = 0; i < n; i += dsp::quantum)
            {
                const auto c = std::min<size_t> (dsp::quantum, n - i);
                std::copy_n (r.left.begin() + static_cast<std::ptrdiff_t> (a + i), c, l.begin());
                std::copy_n (r.right.begin() + static_cast<std::ptrdiff_t> (a + i), c, rr.begin());
                stage.process (l.data(), rr.data(), static_cast<int> (c));
                meter.add (l.data(), rr.data(), static_cast<int> (c));
            }
            return meter;
        };
        const double part = through (m, from, length, false).integrated(); // (with the tone, without gain)
        const double whole = length == r.left.size() ? part : through (m, 0, r.left.size(), false).integrated();
        const double aim = target + (part - whole);
        bool held = false;
        m.gain = std::clamp (aim - part, -20.0, 30.0);
        for (int i = 0; i < 7 && ! stopped(); ++i)
        {
            say (.78 + i * .02, "Making it loud, without crackle...");
            const double got = through (m, from, length, false).integrated(), miss = aim - got;
            if (std::abs (miss) < .15)
                break;
            // what limiting took: more than 4 dB and it would sound squashed
            const double lost = part + m.gain - got;
            if (miss > 0 && lost > 4)
            {
                held = true;
                break;
            }
            m.gain = std::clamp (m.gain + (miss > 0 ? std::min (miss * 1.3, 4.5 - lost) : miss), -24.0, 30.0);
        }
        m.gain = std::round (m.gain * 10) / 10;
        js::set (song, "finish", js::obj ({ { "on", true }, { "eq", juce::Array<juce::var> { m.eq[0], m.eq[1], m.eq[2], m.eq[3] } }, { "gain", m.gain }, { "ceil", m.ceiling }, { "goal", target },
                                            { "like", goal.like ? goal.likeName : String() } }));
        apply (S, js::obj ({ { "song", song } }));
        say (.93, "Checking the result...");
        auto done = through (m, 0, r.left.size(), true);
        if (const double over = done.truePeakDb() + 1; over > .05 && ! stopped()) // (a peak between samples the limiter's quick look missed)
        {
            m.ceiling = std::round ((-1 - over) * 100) / 100;
            js::set (js::get (song, "finish"), "ceil", m.ceiling);
            js::set (S, "finish", js::deepCopy (js::get (song, "finish")));
            done = through (m, 0, r.left.size(), true);
        }
        out.after = { done.integrated(), done.truePeakDb(), done.sideShare(), done.bands() };
        juce::StringArray tone;
        const char* const more[] { "more deep bass", "more warmth", "more presence", "more air" };
        const char* const less[] { "less deep bass", "less mud", "less harshness", "less hiss" };
        for (size_t i = 0; i < 4; ++i)
            if (std::abs (m.eq[i]) >= .8)
                tone.add (m.eq[i] > 0 ? more[i] : less[i]);
        out.said.add ("Master: " + (! full ? String ("there is little besides drums and bass yet, so the tone stays as it is") : tone.isEmpty() ? String ("the tone was fine as it is") : listed (tone)) + (goal.like ? ", closer to " + (goal.likeName.isNotEmpty() ? goal.likeName : String ("that song")) : String()));
        out.said.add ("Loudness: from " + loudnessText (out.before.lufs) + " to " + loudnessText (out.after.lufs) + ", peaks at " + String (out.after.peakDb, 1) + " dB, so it never clips"
                      + (held ? ". Any louder and the drums would start to sound squashed" : ""));
    }
    else
    {
        r = render (S, false, nullptr, .4, .95, "Listening to the result...");
        out.after = measure (r.left, r.right, renderRate, stop);
    }
    if (stopped())
        return {};
    out.changes = js::obj ({ { "channels", changed }, { "song", song } });
    out.was = js::obj ({ { "channels", were }, { "song", songWas } });
    say (1, {});
    return out;
}
} // namespace bb::mix
