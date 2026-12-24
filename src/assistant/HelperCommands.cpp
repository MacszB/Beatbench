#include "assistant/HelperCommands.h"
#include "assistant/HelperSeveral.h"

#include "assistant/Actions.h"
#include "assistant/HelperEdits.h"
#include "assistant/HelperStyles.h"
#include "assistant/HelperWords.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/ProjectState.h"
#include "model/SoundCatalog.h"

#include <cmath>
#include <map>
#include <regex>
#include <set>

namespace bb::assistant
{
namespace
{
using namespace words;
using js::obj;

// ---------------------------------------------------------------------------
// "mute the kick", "more reverb on the lead", "the bass is too loud", "pan the hats left"
bool mixCommand (const String& t, Context& cx, Reply& r)
{
    double amt = amountOf (t);
    const auto setAll = [&] (const Targets& tg, const char* act, const char* key, double dflt, double lo, double hi, const std::function<double (double)>& f, juce::Array<double>& got)
    {
        for (auto& c : tg.list)
        {
            const double v = std::round (std::clamp (f (cx.value (c, key, dflt)), lo, hi) * 1000) / 1000;
            cx.now[idOf (c) + "." + key] = v;
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { act, v } });
            got.add (v);
        }
        cx.about (tg);
    };
    const auto noSuch = [&] (const Targets& tg)
    {
        if (tg.missing == "vocal")
        {
            r.say.add ("There are no vocals in this project yet. The vocal studio (F8) records or imports them.");
            return true;
        }
        r.say.add ("There's no " + soundNameOf (tg.missing).toLowerCase() + " in this project. Say \"add a " + soundNameOf (tg.missing).toLowerCase() + "\" to get one.");
        return true;
    };

    // --- "turn off the hats", "turn them back on"
    if (const auto m = match (t, L"^(?:turn|switch) (?:(off|on)\\b(.*)|(.*?)(?: back)? (off|on))$"); ! m.isEmpty())
    {
        const auto what = m[2] + m[3];
        const bool on = (m[1] + m[4]).equalsIgnoreCase ("on");
        if (const auto tg = targetsIn (what, cx.S); (! tg.list.empty() || has (what, itRe)) && besidesNames (replaced (what, L"\\b(back|them|those|these)\\b", L" "), cx.S).isEmpty())
            return mixCommand ((on ? "unmute " : "mute ") + what.trim(), cx, r);
    }
    // --- mute and solo
    if (const auto m = match (t, L"\\b(unmute|un.?mute|mute|silence|kill|unsolo|un.?solo|solo(?! (melody|line|part))|isolate|only (hear|play)|just (hear|play))\\b"); ! m.isEmpty())
    {
        const auto w = m[1];
        const bool solo = w.contains ("solo") || w == "isolate" || w.startsWith ("only") || w.startsWith ("just");
        const bool on = ! w.startsWith ("un") && ! has (t, L"\\b(off|no more|stop)\\b");
        auto tg = ! on && ! targetsIn (t, cx.S).any() && cx.last.empty() ? targetsIn ("everything", cx.S) : cx.resolve (t, true);
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        if (tg.master)
            tg = targetsIn ("everything", cx.S);
        for (auto& c : tg.list)
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { solo ? "solo" : "mute", on } });
        cx.about (tg);
        r.say.add (solo ? (on ? "Only " + tg.names() + " can be heard now. Say \"unsolo\" to hear the rest again." : "Solo is off for " + tg.names() + ".")
                        : (on ? "Muted " + tg.names() + "." : "Unmuted " + tg.names() + "."));
        return true;
    }

    struct Fx
    {
        const wchar_t* re;
        const char *act, *key, *name;
        double dflt, step;
    };
    static const std::vector<Fx> fx {
        { L"\\b(reverb|verb|spacious|roomy|wet(ter)?|dr(y|ier)|room sound|hall|cathedral|space|distant|far(ther|ther away| away)|washed.?out)\\b", "reverb", "rev", "reverb", 0, .2 },
        { L"\\b(delays?|delayed|echo(es|ey|y)?|ping.?pong|repeats)\\b", "delay", "dly", "delay", 0, .2 },
        { L"\\b(distort(ion|ed)?|overdrive|drive|saturat(e|ed|ion)|grit|gritt(y|ier)|crunch(y|ier)?|dirt(y|ier)?|fuzz(y)?|warm(er|th)?)\\b", "drive", "drv", "drive", 0, .2 },
        { L"\\b(wid(e|er|en|th)|stereo|narrow(er)?|mono|spread)\\b", "width", "wid", "stereo width", 0, .25 },
    };
    const bool eqWords = has (t, L"\\b(eq|equali[sz]e|low ?end|lows|low (freq|frequenc)|mids?|mid.?range|highs|treble|top ?end|air|airy|muddy|mud|boomy|boxy|harsh|shrill|tinny|sibilan(t|ce)|thin|fat(ter)?|thick(er)?|full(er)?|crisp(er)?|sparkle)\\b");

    // --- effects
    for (auto& f : fx)
    {
        if (! has (t, f.re))
            continue;
        const auto rest = replaced (t, f.re, L" ");
        const auto tg = [&]
        {
            // ("reverb on the bass": what is left names the channel)
            auto x = cx.instead ? *cx.instead : targetsIn (rest, cx.S);
            return x.any() || x.missing.isNotEmpty() ? x : cx.resolve (rest, has (t, upRe) || has (t, downRe) || has (t, offRe) || percentIn (t));
        }();
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        const String key (f.key);
        const bool nobody = ! cx.instead && cx.last.empty() && (! has (t, itRe) || cx.earlier.empty()) && targetsIn (rest, cx.S).list.empty();
        const bool less = has (t, downRe) || has (t, L"\\b(narrow(er)?)\\b"), off = has (t, offRe) || has (t, L"\\bmono\\b");
        const auto want = percentIn (rest);
        if (tg.master && key == "wid")
        {
            const double v = want ? *want * 2 : off ? 0 : std::clamp (js::toNumber (js::get (cx.S, "mwid")) + (less ? -.25 : .25) * amt, 0.0, 2.0);
            r.act ({ { "do", "master" }, { "width", v } });
            r.say.add ("The whole mix is " + String (v < .05 ? "mono" : less ? "narrower" : "wider") + " now.");
            return true;
        }
        auto list = tg;
        bool lowsLeft = false;
        if (tg.master || nobody)
        {
            list = targetsIn ("everything", cx.S);
            if (! less && ! off) // (the kick and the bass stay dry)
                lowsLeft = std::erase_if (list.list, [] (auto& c) { return juce::StringArray { "Kicks", "808s", "Bass" }.contains (catOf (c)); }) > 0;
            if (list.list.empty())
                return false;
        }
        const auto who = lowsLeft ? String ("everything but the kick and bass") : list.names();
        juce::Array<double> got;
        setAll (list, f.act, f.key, f.dflt, 0, 1, [&] (double v) { return want ? *want : off ? 0.0 : v + (less ? -f.step : f.step) * amt; }, got);
        const double v = got.isEmpty() ? 0 : got.getFirst();
        r.say.add (v <= 0 ? (nobody && ! off ? "Less " + String (f.name) + " everywhere." : "No " + String (f.name) + " on " + who + " any more.")
                          : String (less ? "Less " : want ? "Set the " : "More ") + f.name + " on " + who + (list.list.size() == 1 || want ? ": it's at " + pct (v) + "." : "."));
        return true;
    }

    // --- glide
    if (has (t, L"\\b(glid(e|es|ing)|slid(e|es|ing)|portamento)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool off = has (t, offRe) || has (t, L"\\b(don't|do not|stop)\\b");
        for (auto& c : tg.list)
            r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "glide", off ? 0 : 120 }, { "legato", true } });
        cx.about (tg);
        r.say.add (off ? "Notes on " + tg.names() + " no longer slide." : "Notes that touch or overlap on " + tg.names() + " slide into each other now. The Glide knob under the channel rack sets how long it takes.");
        return true;
    }

    // --- pan
    if (has (t, L"\\b(pan(ned|ning)?|to the (left|right|middle|cent(er|re))|hard (left|right)|(left|right) (side|ear|speaker)|cent(er|re)(ed)?)\\b"))
    {
        const auto tg = cx.resolve (replaced (t, L"\\b(pan|left|right|middle|cent(er|re))\\b", L" "), true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const auto want = percentIn (t);
        const bool left = has (t, L"\\bleft\\b"), right = has (t, L"\\bright\\b"), mid = ! left && ! right;
        const double v = mid ? 0 : (left ? -1 : 1) * (has (t, L"\\b(hard|full|fully|all the way|completely)\\b") ? 1.0 : want ? *want : std::min (1.0, .5 * amt));
        juce::Array<double> got;
        setAll (tg, "pan", "pan", 0, -1, 1, [v] (double) { return v; }, got);
        r.say.add ("Panned " + tg.names() + (mid ? String (" to the middle.") : " " + pct (std::abs (v)) + " " + (left ? "left." : "right.")));
        return true;
    }

    // --- pitch
    if (has (t, L"\\b(octaves?|semi.?tones?|transpose|tune|pitch(ed)?|half ?steps?)\\b") && ! has (t, L"\\b(auto.?tune|tuned? to|pitch correct|bend)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const auto n = match (t, L"(\\d+) ?(octave|semi|half|st\\b)");
        const bool oct = has (t, L"\\boctaves?\\b"), down = has (t, L"\\b(down|lower|deeper|below|minus|drop)\\b") || has (t, L"-\\d");
        const double by = (n.isEmpty() ? 1 : std::min (24, n[1].getIntValue())) * (oct ? 12 : 1) * (down ? -1 : 1);
        juce::Array<double> got;
        setAll (tg, "tune", "tune", 0, -24, 24, [by] (double v) { return v + by; }, got);
        r.say.add ("Tuned " + tg.names() + " " + (oct ? String (std::abs (by) / 12, 0) + " octave" + (std::abs (by) > 12 ? "s" : "") : String (std::abs (by), 0) + " semitone" + (std::abs (by) > 1 ? "s" : ""))
                   + (down ? " down." : " up."));
        return true;
    }

    // --- EQ and tone
    const bool bassBand = has (t, L"^(more|less|too much|not enough) bass$|\\b(more|less|add|boost|cut|some) (low |deep )?bass (in|to|on|from|for)\\b");
    if (eqWords || bassBand)
    {
        struct Band
        {
            const wchar_t* re;
            const char* band;
            int index;
            double by; // 0: as the words say
            const char* say;
        };
        static const std::vector<Band> bands {
            { L"\\b(muddy|mud|boomy)\\b", "low", 0, -4, "Took some low end out of " },
            { L"\\b(boxy|nasal|honky)\\b", "mid", 1, -3, "Took some mids out of " },
            { L"\\b(harsh|shrill|tinny|sibilan(t|ce))\\b", "high", 2, -4, "Took the edge off the highs of " },
            { L"\\b(thin|fat(ter)?|thick(er)?|full(er)?)\\b", "low", 0, 3, "Added low end to " },
            { L"\\b(crisp(er)?|sparkle|air|airy)\\b", "high", 2, 3, "Added highs to " },
            { L"\\b(low ?end|lows|low (freq|frequenc)|bass (in|to|on|from|for))\\b|^(more|less|too much|not enough) bass$", "low", 0, 0, "the low end of " },
            { L"\\b(mids?|mid.?range)\\b", "mid", 1, 0, "the mids of " },
            { L"\\b(highs|treble|top ?end)\\b", "high", 2, 0, "the highs of " },
        };
        for (auto& b : bands)
        {
            if (! has (t, b.re))
                continue;
            const auto rest = replaced (replaced (t, b.re, L" "), L"\\b(bass (in|to|on|from|for)|low ?end)\\b", L" ");
            auto tg = cx.instead ? *cx.instead : targetsIn (rest, cx.S);
            if (! tg.any() && tg.missing.isEmpty())
                tg = cx.resolve (rest, false);
            if (! tg.any() && tg.missing.isEmpty()) // the whole song's: lows belong to the kick and bass
                tg = targetsIn (b.index == 0 && ! has (t, L"\\b(muddy|mud|boomy)\\b") ? "kick and bass" : "everything", cx.S);
            if (! tg.any())
                return tg.missing.isNotEmpty() && noSuch (tg);
            if (tg.master)
                tg = targetsIn ("everything", cx.S);
            const bool less = has (t, downRe) || has (t, offRe);
            const double by = (juce::exactlyEqual (b.by, 0.0) ? (less ? -3.0 : 3.0) : b.by) * amt;
            for (auto& c : tg.list)
            {
                const auto e = js::get (c, "eq");
                const double was = e.getArray() != nullptr && b.index < e.size() ? js::toNumber (e[b.index]) : 0;
                r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "eq", obj ({ { b.band, std::clamp (was + by, -12.0, 12.0) } }) } });
            }
            cx.about (tg);
            r.say.add (juce::exactlyEqual (b.by, 0.0) ? String (less ? "Turned down " : "Turned up ") + b.say + tg.names() + " by " + String (std::abs (by), 1) + " dB."
                                                      : b.say + tg.names() + " (" + String (std::abs (by), 1) + " dB on its EQ).");
            return true;
        }
    }
    if (has (t, L"\\b(dark(er)?|bright(er)?|dull(er)?|muffled|mellow(er)?|sharper)\\b") && ! has (t, L"\\b(beat|chords?|melody|progression|bass ?line|pattern|song|something)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool dark = has (t, L"\\b(dark(er)?|dull(er)?|mellow(er)?)\\b") != has (t, L"\\b(too|less|not so)\\b");
        juce::Array<double> got;
        setAll (tg, "tone", "tone", .6, 0, 1, [&] (double v) { return v + (dark ? -.18 : .18) * amt; }, got);
        r.say.add ("Made " + tg.names() + (dark ? " darker" : " brighter") + " with the Tone knob.");
        return true;
    }

    if (has (t, L"\\b(punch(y|ier)?|snapp(y|ier)|hits? (hard(er)?|weak(ly)?)|weak|knocks?|slaps?|thump(y|ier)?|big(ger)?|huge|massive|power(ful)?|strong(er)?|beef(y|ier)|impact)\\b") && ! has (t, L"\\b(room|space|song|mix|picture)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        juce::Array<double> got;
        setAll (tg, "drive", "drv", 0, 0, 1, [&] (double v) { return v + .15 * amt; }, got);
        setAll (tg, "release", "rel", 1.0 / 3, 0, 1, [&] (double v) { return v - .1 * amt; }, got);
        setAll (tg, "vol", "vol", .8, 0, 1, [&] (double v) { return v + .06 * amt; }, got);
        r.say.add ("Made " + tg.names() + " punchier: more drive, a shorter tail and a little more volume.");
        return true;
    }
    // --- shape
    if (has (t, L"\\b(short(er)?|longer|sustain(ed)?|tight(er)?|soft(er)? attack|slow(er)? attack|fade in slower|release|ring out)\\b")
        && ! has (t, L"\\b(song|pattern|loop|bars?|clip|notes?|intro|outro|verse|chorus|bridge|drop|break ?down|build.?up|ending)\\b"))
    {
        const auto tg = cx.resolve (t, true);
        if (! tg.any() || tg.master)
            return tg.missing.isNotEmpty() && noSuch (tg);
        juce::Array<double> got;
        if (has (t, L"\\battack\\b"))
        {
            setAll (tg, "attack", "att", 0, 0, 1, [&] (double v) { return v + .25 * amt; }, got);
            r.say.add ("Notes on " + tg.names() + " fade in more softly.");
        }
        else
        {
            const bool longer = has (t, L"\\b(longer|sustain(ed)?|ring out|more release)\\b");
            setAll (tg, "release", "rel", 1.0 / 3, 0, 1, [&] (double v) { return v + (longer ? .2 : -.15) * amt; }, got);
            r.say.add (longer ? "Notes on " + tg.names() + " ring longer." : "Made " + tg.names() + " shorter and tighter.");
        }
        return true;
    }

    // --- loudness (last: "turn up the reverb" is above)
    const bool loud = has (t, L"\\b(loud(er)?|quiet(er)?|soft(er)?|volume|level|gain|annoying|drown(s|ing)?|cover(s|ing) (up )?|overwhelm(s|ing)?|dominat(es|ing)|st(icks?|ands?) out|cut(s|ting)? through|lost in|hidden|invisible|in the (back(ground)?|front)|(further|farther|sit|more) (back|behind)|turn(ed)? .*\\b(up|down)|turn (up|down)|too (loud|quiet|soft|low|high)|can'?t hear|cannot hear|can barely hear|buried|drowned|crank|overpowering|(bring|pull|push|move) .*\\b(up|down|back|forward|out))\\b");
    // "the hats at 50%"
    const bool level = percentIn (t).has_value() && besidesNames (replaced (t, L"\\d+(\\.\\d+)? ?(%|percent)|\\b(at|set|put|half|max|full)\\b", L" "), cx.S).isEmpty();
    const bool moreOf = has (t, L"^(more|less|boost|lower|raise|reduce)\\b") && besidesNames (replaced (t, L"^\\w+|\\b(a (little )?(bit|lot|touch)|much|slightly|\\d+ ?(%|percent)?)\\b", L" "), cx.S).isEmpty();
    if (loud || moreOf || level)
    {
        auto tg = cx.resolve (replaced (t, L"\\bin the mix\\b", L" "), false);
        if (loud && ! cx.instead && cx.last.empty() && (cx.earlier.empty() || ! has (t, itRe)) && ! has (t, L"\\b(bass|lows?)\\b") && tg.missing.isEmpty() && targetsIn (replaced (t, L"\\bin the mix\\b", L" "), cx.S).list.empty())
        {
            tg.list.clear(); // "louder", "turn it down"
            tg.master = true;
        }
        if (! tg.any())
            return tg.missing.isNotEmpty() && noSuch (tg);
        const bool down = has (t, L"\\b(too (loud|high|much|strong|hot)|overpowering|annoying|drown(s|ing)?|cover(s|ing)|overwhelm(s|ing)?|dominat(es|ing)|(sticks?|stands?) out too|in the back(ground)?|(further|farther|sit|more) (back|behind)|(not|less) so loud|not (as|that) loud)\\b") || (has (t, L"\\b(quiet(er)?|soft(er)?|down|lower|less|reduce|decrease|back)\\b") && ! has (t, L"\\btoo (quiet|soft|low)\\b|\\b(buried|drowned|lost|can'?t (even )?hear|barely hear|hidden)\\b"));
        const bool relative = has (t, L"\\bby (about )?\\d+ ?(%|percent)");
        const auto want = relative ? std::nullopt : percentIn (t);
        if (relative)
            amt = percentIn (t).value_or (.12) / .12; // "down by 20%"
        if (tg.master || (tg.all && want))
        {
            const double was = cx.now.count ("master") != 0 ? cx.now["master"] : js::toNumber (js::get (cx.S, "master"));
            const double v = std::clamp (want ? *want : was + (down ? -.12 : .12) * amt, 0.0, 1.2);
            cx.now["master"] = v;
            r.act ({ { "do", "master" }, { "vol", v } });
            r.say.add ("The whole song is " + String (want ? "at " + pct (v) : down ? "quieter (" + pct (v) + ")" : "louder (" + pct (v) + ")") + ". That's the Master volume.");
            return true;
        }
        juce::Array<double> got;
        setAll (tg, "vol", "vol", .8, 0, 1, [&] (double v) { return want ? *want : v + (down ? -.12 : .12) * amt; }, got);
        const double v = got.isEmpty() ? 0 : got.getFirst();
        r.say.add (want ? "Set the volume of " + tg.names() + " to " + pct (v) + "."
                        : "Turned " + tg.names() + (down ? " down" : " up") + (tg.list.size() == 1 ? " to " + pct (v) + "." : "."));
        if (! want && ! down && v >= 1 && tg.list.size() == 1)
            r.say.add ("That's as loud as the channel goes; turn the others down if it still doesn't stand out.");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// "kick on every beat", "snare on 2 and 4"
bool stepsCommand (const String& t, Context& cx, Reply& r)
{
    const auto st = stepsIn (t);
    if (! st)
        return false;
    // the drum: named, or "it"; one the project hasn't got is added
    const auto rest = replaced (t, L"\\b(four|4) (on|to) the floor\\b", L" ");
    auto tg = cx.resolve (rest, false);
    if (! tg.any() && tg.missing.isEmpty() && has (t, L"\\bthe floor\\b"))
    {
        tg = targetsIn ("kick", cx.S);
        if (! tg.any())
            tg.missing = "kick";
    }
    if (tg.master || tg.all || tg.drums || (tg.list.empty() && tg.missing.isEmpty()))
        return false;
    const int len = std::max (16, static_cast<int> (js::toNumber (js::get (model::curPat (cx.S), "len"))));
    const auto steps = String::repeatedString (st->first, (len + 15) / 16).substring (0, len);
    juce::StringArray names;
    if (tg.list.empty())
    {
        r.act ({ { "do", "steps" }, { "channel", tg.missing }, { "steps", steps } });
        names.add (soundNameOf (tg.missing));
    }
    for (auto& c : tg.list)
    {
        r.act ({ { "do", "steps" }, { "channel", idOf (c) }, { "steps", steps } });
        names.add (nameOf (c));
    }
    r.act ({ { "do", "open" }, { "window", "rack" } });
    cx.about (tg);
    r.say.add ("The " + names.joinIntoString (" and the ") + (names.size() > 1 ? " hit " : " hits ") + st->second + " in this pattern now.");
    return true;
}

// ---------------------------------------------------------------------------
std::optional<int> keyOf (const String& note, const String& accidental)
{
    const auto k = model::keyIndex (note.toUpperCase());
    if (! k)
        return std::nullopt;
    const auto a = accidental.toLowerCase();
    return (*k + (a == "#" || a == "sharp" ? 1 : a == "b" || a == "flat" ? -1 : 0) + 12) % 12;
}
constexpr auto scaleWords = L"(harmonic minor|major pentatonic|minor pentatonic|pentatonic|major|minor|maj|min|dorian|phrygian|mixolydian)";
String scaleNamed (const String& w)
{
    const auto s = w.toLowerCase();
    return s == "maj" ? "major" : s == "min" || s == "m" ? "minor" : s == "pentatonic" ? "minor pentatonic" : s;
}

bool projectCommand (const String& t, const String& raw, Context& cx, Reply& r)
{
    const auto& S = cx.S;
    // --- tempo
    if (! has (t, L"\\b(make|write|create|give|generate)\\b.*\\b(beat|drums?|groove|chords?|melody|bass|pattern|song|loop)\\b"))
    {
        const double was = js::toNumber (js::get (S, "bpm"));
        auto m = match (t, L"\\b(?:tempo|bpm|speed)\\b\\D{0,12}(\\d{2,3}(?:\\.\\d+)?)");
        if (m.isEmpty())
            m = match (t, L"(\\d{2,3}(?:\\.\\d+)?) ?(?:bpm|beats per minute)");
        double to = 0;
        const bool speedWords = has (t, L"\\b(tempo|bpm|speed|faster|slower|slow(er)? (it |this |the song |the beat )?down|double.?time|half.?time)\\b");
        if (! m.isEmpty() && ! has (t, L"\\b(by|up|down) \\d"))
            to = m[1].getDoubleValue();
        else if (speedWords && ! has (t, L"\\b(attack|release|glide|knob)\\b"))
        {
            const auto by = match (t, L"\\b(?:by|up|down) (\\d+)");
            const double d = by.isEmpty() ? 10 * amountOf (t) : by[1].getDoubleValue();
            if (has (t, L"\\bdouble\\b"))
                to = was * 2;
            else if (has (t, L"\\bhalf\\b"))
                to = was / 2;
            else if (has (t, L"\\b(slower|slow|down|lower|decrease|reduce)\\b"))
                to = was - d;
            else if (has (t, L"\\b(faster|speed (it |this |the song |the beat |things )?up|up|higher|increase|raise)\\b"))
                to = was + d;
        }
        else if (has (t, L"\\btoo (slow|fast)\\b"))
            to = was + (has (t, L"\\btoo slow\\b") ? 10 : -10) * (has (t, L"\\b(way|much|far)\\b") ? 2 : 1);
        if (to > 0)
        {
            if (to < 40 || to > 240)
            {
                r.say.add ("The tempo can be anything from 40 to 240 BPM.");
                return true;
            }
            r.act ({ { "do", "tempo" }, { "bpm", to } });
            r.say.add ("Tempo set to " + String (to, juce::exactlyEqual (to, std::round (to)) ? 0 : 1) + " BPM.");
            return true;
        }
    }
    // --- key and scale
    if ((has (t, L"\\b(key|scale)\\b") && ! has (t, L"\\b(keyboard|keys)\\b")) || has (t, (std::wstring (L"^(change to |switch to |in |use )?[a-g]\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"$").c_str()))
    {
        if (has (t, L"\\b(off|remove|no|clear|turn off|hide)\\b"))
        {
            r.act ({ { "do", "scale" }, { "scale", "off" } });
            r.say.add ("The piano roll shows every note the same again.");
            return true;
        }
        const auto m = match (t, (std::wstring (L"\\b([a-g])\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"\\b").c_str());
        const auto only = match (t, (std::wstring (L"\\b") + scaleWords + L"\\b").c_str());
        const auto noteOnly = match (raw, L"\\b(?:to|of|in|is|=)\\s+([A-Ga-g])\\s?(#|sharp|b|flat)?\\s*$");
        const auto sc = js::get (S, "scale").toString();
        if (! m.isEmpty() || ! only.isEmpty() || ! noteOnly.isEmpty())
        {
            const auto k = ! m.isEmpty() ? keyOf (m[1], m[2]) : ! noteOnly.isEmpty() ? keyOf (noteOnly[1], noteOnly[2]) : std::optional<int> (static_cast<int> (js::toNumber (js::get (S, "key"))) % 12);
            const auto scale = ! m.isEmpty() ? scaleNamed (m[3]) : ! only.isEmpty() ? scaleNamed (only[1]) : sc == "off" || sc.isEmpty() ? String ("minor") : sc;
            const auto key = model::noteNames()[static_cast<size_t> (k.value_or (0))];
            r.act ({ { "do", "scale" }, { "key", key }, { "scale", scale } });
            r.say.add ("The song's key is " + key + " " + scale + " now: its notes are lit in the piano roll, and what I write uses it.");
            return true;
        }
    }
    // --- swing
    if (has (t, L"\\b(swing|swung|shuffle|bounce|bouncy|bouncier|groovy|groovier|straight (timing|feel|beat|time)|play straight)\\b") && ! has (t, L"\\b(an?|some) (\\w+ )?(bouncy|groovy)\\b") && ! has (t, L"\\b(beat|bass|melody|chords?)\\b.*\\b(with|and)\\b") && ! has (t, L"\\b(make|write|give).*\\b(beat|groove|bass ?line)\\b"))
    {
        const double was = js::toNumber (js::get (S, "swing"));
        const auto want = percentIn (t);
        const bool off = has (t, offRe) || has (t, L"\\bstraight\\b"), less = has (t, downRe);
        const double v = std::clamp (want ? *want * .6 : off ? 0.0 : was + (less ? -.12 : .15) * amountOf (t), 0.0, .6);
        r.act ({ { "do", "swing" }, { "amount", v } });
        r.say.add (v <= 0 ? "Swing is off: every step is right on the grid." : "Swing is at " + pct (v / .6) + ". Press Space to feel it.");
        return true;
    }
    // --- the feel
    if (const auto m = match (t, L"\\b(humani[sz]e|more human|less robotic|loosen|looser|laid.?back|drunk|rushed|quanti[sz]e)\\b"); ! m.isEmpty())
    {
        const bool grid = m[1].startsWith ("quanti"), laid = m[1].startsWith ("laid"), rush = m[1] == "rushed";
        if (grid)
            r.act ({ { "do", "groove" }, { "type", "none" } });
        else
            r.act ({ { "do", "groove" }, { "type", laid ? "laid" : rush ? "push" : "drunk" }, { "amount", std::min (1.0, .4 * amountOf (t)) } });
        r.say.add (grid ? "The groove is off: this pattern plays exactly on its steps. Notes played off the grid can be quantized under Tools in the piano roll (F7)."
                        : laid ? "This pattern plays a touch behind the beat now." : rush ? "This pattern pushes ahead of the beat now." : "This pattern plays a little loosely now, like a person would. Its Groove in the channel rack sets how much.");
        return true;
    }
    if (has (t, L"\\b(hard(er)?|heav(y|ier)|aggressive|energetic|energy|hype|hit(s)? harder|intense|epic)\\b") && has (t, L"^(make|give|more|add|turn)\\b") && has (t, L"\\b(it|this|that|beat|drums?|song|track|energy|energetic|aggressive|intense)\\b")
        && ! has (t, L"\\b(an?|new|me an?|another) .*(beat|song|track|melody|drums)\\b"))
    {
        const auto drums = targetsIn ("drums", S);
        if (! drums.list.empty())
        {
            for (auto& c : drums.list)
                r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "drive", std::min (1.0, cx.value (c, "drv", 0) + .15) }, { "vol", std::min (1.0, cx.value (c, "vol", .8) + .06) } });
            const double bpm = std::min (200.0, js::toNumber (js::get (S, "bpm")) + 4);
            r.act ({ { "do", "tempo" }, { "bpm", bpm } });
            r.say.add ("Gave the drums some drive and volume, and the song 4 BPM more. If you want more still, say \"distort the bass\" or \"add a crash on 1\".");
            return true;
        }
    }
    // --- a layer: another sound playing the same notes
    if (has (t, L"\\b(layer|double|thicken)\\b") && ! has (t, L"\\b(tempo|speed|length|pattern|bpm|time)\\b"))
    {
        const auto m = match (t, L"^(?:.*?\\b(?:layer|double|thicken)\\b)\\s*(?:up )?(?:on |to |for )?(.*?)\\s*(?:\\b(?:with|using|over|under)\\b\\s*(?:an? |the |some )?(.*))?$");
        const int octave = has (t, L"\\b(octave (up|higher|above)|higher octave|up an octave)\\b") ? 1 : has (t, L"\\b(octave (down|lower|below)|lower octave|down an octave)\\b") ? -1 : 0;
        const auto strip = [] (const String& s) { return replaced (s, L"\\b(an? |one )?(octave (up|down|higher|lower|above|below)|(higher|lower) octave|up|down)\\b", L" ").trim(); };
        const auto what = m.isEmpty() ? String() : strip (m[1]), with = m.isEmpty() ? String() : strip (m[2]);
        auto tg = cx.resolve (what.isEmpty() ? String ("it") : what, true);
        if (! tg.any() && tg.missing.isNotEmpty())
        {
            r.say.add ("There is no " + tg.missing + " in this project to layer. Add one first, or name another channel.");
            return true;
        }
        const auto sound = with.isEmpty() ? String() : model::findSound (with);
        if (with.isNotEmpty() && sound.isEmpty())
        {
            r.say.add ("I don't have a sound like \"" + with + "\". Try \"layer the lead with strings\", or leave out the sound and I'll pick one.");
            return true;
        }
        int n = 0;
        for (auto& c : tg.list)
            if (const auto type = js::get (c, "type").toString(); n < 3 && type != "vocal" && type != "audio")
            {
                r.act ({ { "do", "layer" }, { "channel", idOf (c) }, { "sound", sound.isNotEmpty() ? sound : model::layerFor (type) }, { "octave", octave } });
                ++n;
            }
        if (n == 0)
            r.say.add ("Which channel should I layer? Say, for example, \"layer the lead with strings\".");
        else
            r.say.add ("Added a second, quieter sound that plays the same notes" + String (octave > 0 ? " an octave up" : octave < 0 ? " an octave down" : "") + ". Turn it up or down with its volume knob until the two sound like one.");
        return true;
    }
    // --- fuller, and a polish: what usually helps, done in one go
    if (has (t, L"^(make|get|let)\\b.*\\b(fuller|bigger|thicker|richer|wider|less (thin|empty|bare)|more full|huge|massive)\\b") && ! targetsIn (t, S).any() && cx.last.empty() && ! (cx.earlier.size() == 1 && has (t, itRe)))
    {
        juce::StringArray wide;
        juce::var most;
        int notes = 0;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (juce::StringArray { "Leads", "Pads", "Keys", "Plucks", "Mallets & Bells", "Strings & Brass", "Chords & Stabs", "Vox" }.contains (catOf (c)))
                {
                    r.act ({ { "do", "mix" }, { "channel", idOf (c) }, { "width", std::max (.45, cx.value (c, "wid", 0)) }, { "reverb", std::max (.22, cx.value (c, "rev", 0)) } });
                    wide.add (nameOf (c));
                    const int n = js::get (js::get (js::get (model::curPat (S), "data"), idOf (c).toRawUTF8()), "notes").size();
                    if (n > notes)
                    {
                        notes = n;
                        most = c;
                    }
                }
        if (wide.isEmpty())
        {
            r.say.add ("There is no melody or chord sound in here yet to make bigger. Try \"add chords in A minor\", then ask again.");
            return true;
        }
        if (js::truthy (most))
            r.act ({ { "do", "layer" }, { "channel", idOf (most) }, { "sound", model::layerFor (js::get (most, "type").toString()) } });
        r.say.add ("Widened " + wide.joinIntoString (", ") + " with a little more reverb" + (js::truthy (most) ? ", and layered " + nameOf (most) + " with a second sound" : String()) + ". The kick and the bass stay in the middle, where they are strongest. Say \"undo\" if you liked it better before.");
        return true;
    }
    if ((has (t, L"\\b(sounds?|be|it|this|beat|song|track|mix) (sound )?(better|nicer|good|professional|pro|cleaner|clean|polished|finished|cool(er)?)\\b") && has (t, L"^(make|get|fix|improve)\\b"))
        || has (t, L"^(polish|clean up|master|mix|improve|fix)( (it|this|that|up|my|the|beat|song|track|mix|whole|thing))*$"))
    {
        r.act ({ { "do", "finish" }, { "balance", true }, { "master", true }, { "loud", "loud" } });
        r.say.add ("I'm listening to your song now. I'll balance the channels, set the tone and make it as loud as released songs, without crackle. When it's done you can switch between before and after, and one undo takes it back. If something still bothers you, name it: \"the bass is too loud\", \"the pad sounds muddy\".");
        return true;
    }
    // --- the metronome
    if (has (t, L"\\b(metronome|click track|the click)\\b") && (has (t, L"\\b(on|off|start|stop|enable|disable|no|mute)\\b")))
    {
        const bool on = ! has (t, L"\\b(off|stop|disable|no|mute)\\b");
        r.act ({ { "do", "metronome" }, { "on", on } });
        r.say.add (on ? "The metronome is on." : "The metronome is off.");
        return true;
    }
    // --- undo
    if (const auto m = match (t, L"^(undo|redo|go back|revert|rollback|roll back|never ?mind|nvm|take (that|it) back|i don'?t like (it|that|this)$|wrong$|(no|nah|nope),? (not|that|wrong|i (meant|didn)).*|not (like )?(that|this|what i).*|put (it|that) back|change it back|bring (it|that) back|(i )?liked? (it )?(better )?(before|how it was).*|(it|that) (was|sounded) better before.*|"
                                  L"(it|that) (sounds|is) worse.*|that'?s (worse|wrong|not (it|right|what i.*))|you (messed|ruined|broke) (it|that).*|i didn'?t (want|mean|ask).*|get rid of that$|remove that$)"); ! m.isEmpty())
    {
        const bool redo = t.startsWith ("redo");
        const auto times = match (t, L"\\b(\\d+)\\b");
        for (int i = times.isEmpty() ? 1 : std::clamp (times[1].getIntValue(), 1, 20); --i >= 0;)
            r.act ({ { "do", redo ? "redo" : "undo" } });
        r.say.add (redo ? "Done again." : ! times.isEmpty() && times[1].getIntValue() > 1 ? "Took back the last " + times[1] + " changes. Say \"redo\" to get one back." : "Took back the last change (Ctrl+Z). Say \"redo\" to get it back.");
        return true;
    }
    // --- looping
    if (has (t, L"\\bloop\\b") && ! has (t, L"\\b(make|write|give|drum|sample)\\b"))
    {
        if (has (t, offRe) || has (t, L"\\bunloop\\b"))
        {
            r.act ({ { "do", "loop" }, { "off", true } });
            r.say.add ("The loop is gone: the song plays to its end.");
            return true;
        }
        const auto m = match (t, L"(?:bars?|from)\\s*(?:bars?\\s*)?(\\d+)(?:\\s*(?:to|-|until|till|through|and)\\s*(?:bars?\\s*)?(\\d+))?");
        if (! m.isEmpty())
        {
            const int a = std::max (1, m[1].getIntValue()), b = m[2].isEmpty() ? a : std::max (a, m[2].getIntValue());
            r.act ({ { "do", "loop" }, { "from", a }, { "to", b + 1 } });
            r.act ({ { "do", "mode" }, { "value", "song" } });
            r.act ({ { "do", "open" }, { "window", "list" } });
            r.say.add (a == b ? "Song mode loops bar " + String (a) + " now." : "Song mode loops bars " + String (a) + " to " + String (b) + " now.");
            return true;
        }
    }
    // --- song and pattern mode, play, stop
    if (const auto m = match (t, L"\\b(song|pattern) mode\\b"); ! m.isEmpty())
    {
        r.act ({ { "do", "mode" }, { "value", m[1].toLowerCase() } });
        r.say.add (m[1].equalsIgnoreCase ("song") ? "Song mode: Play follows the playlist." : "Pattern mode: Play repeats the pattern you're on.");
        return true;
    }
    if (const auto m = match (t, L"^(?:go to|jump to|play from|start (?:from|at)|skip to|move to) (?:the )?(?:bar (\\d+)|(beginning|start))\\b"); ! m.isEmpty())
    {
        const int bar = std::max (1, m[1].getIntValue());
        r.act ({ { "do", "startAt" }, { "bar", bar } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        if (t.startsWith ("play") || t.startsWith ("start"))
            r.act ({ { "do", "play" } });
        r.say.add ("The song plays from bar " + String (bar) + " now. You can also drag the line in the playlist.");
        return true;
    }
    if (! has (t, L"^play (me )?(an?|some)\\b") && has (t, L"^(play|start( (it|playing|the (song|beat|music|pattern|playback)))?$|start (playing|from|at)|resume|hit play|press play|let me hear|listen)\\b") && ! has (t, L"\\b(on an?|with|then|twice|half as|fast(er)?|slow(er)?|higher|lower|octave|backwards|together)\\b") && ! has (t, L"\\b(on every|on the|on beat|piano roll|recording|marker)\\b"))
    {
        if (has (t, L"\\b(song|arrangement|whole thing|everything|track)\\b"))
            r.act ({ { "do", "mode" }, { "value", "song" } });
        else if (has (t, L"\\b(pattern|beat|loop)\\b"))
            r.act ({ { "do", "mode" }, { "value", "pattern" } });
        r.act ({ { "do", "play" } });
        r.say.add ("Playing. Space stops it.");
        return true;
    }
    if (has (t, L"^(stop|pause|halt|shut up|silence|be quiet|quiet)( (it|playing|the (song|music|beat|track|playback)|playback|music|this|now))?$"))
    {
        r.act ({ { "do", "stop" } });
        r.say.add ("Stopped.");
        return true;
    }
    // --- the end and start of the song
    if (const auto m = match (t, L"\\bfade\\W?(in|out)\\b"); ! m.isEmpty() && ! has (t, L"\\b(sample|clip|sampler)\\b"))
    {
        const bool out = m[1].equalsIgnoreCase ("out");
        auto who = targetsIn (t, S); // "fade in the pad"
        if (who.all || who.drums || who.list.size() > 3)
            who.list.clear();
        const auto [lo, hi] = model::paramRange (who.list.empty() ? "master" : "vol");
        const double full = std::clamp (((who.list.empty() ? js::toNumber (js::get (S, "master")) : cx.value (who.list.front(), "vol", .8)) - lo) / (hi - lo), 0.0, 1.0), bars = model::songLen (S) / 16;
        juce::Array<juce::var> pts;
        if (out)
        {
            pts.add (juce::Array<juce::var> { std::max (1.0, bars - 3), full });
            pts.add (juce::Array<juce::var> { bars + 1, 0.0 });
        }
        else
        {
            pts.add (juce::Array<juce::var> { 1, 0.0 });
            pts.add (juce::Array<juce::var> { std::min (5.0, bars + 1), full });
        }
        if (! who.list.empty())
        {
            for (auto& c : who.list)
                r.act ({ { "do", "automate" }, { "channel", idOf (c) }, { "param", "vol" }, { "points", pts } });
            r.act ({ { "do", "open" }, { "window", "list" } });
            cx.about (who);
            r.say.add (who.names().substring (0, 1).toUpperCase() + who.names().substring (1) + String (out ? " fades out over the last four bars" : " fades in over the first four bars") + " of the song: an automation lane at the bottom of the playlist, where you can drag its points. Song mode plays it.");
            return true;
        }
        r.act ({ { "do", "automate" }, { "channel", "master" }, { "points", pts } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        r.say.add (String ("The song fades ") + (out ? "out over its last four bars" : "in over its first four bars") + ": an automation lane for the master volume, at the bottom of the playlist. Song mode plays it.");
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
String trimmedName (String s)
{
    s = s.trim().unquoted().trimCharactersAtEnd (".!? ");
    return s.substring (0, 1).toUpperCase() + s.substring (1);
}

// channels, sounds and patterns: add, swap, rename, delete, clear, place
bool structureCommand (const String& t, const String& raw, Context& cx, Reply& r, juce::Random& rnd)
{
    const auto& S = cx.S;
    const auto noSound = [&] (const String& what)
    {
        r.say.add ("I couldn't find a sound like \"" + what.trim() + "\". Try a kind of instrument (piano, violin, flute, 808, pad, bell) or look through the browser on the left.");
        return true;
    };
    // --- open a window
    if (has (t, L"^(open|show|bring up|go to|switch to|launch|pull up)\\b"))
    {
        static const std::vector<std::tuple<const wchar_t*, const char*, const char*>> windows {
            { L"\\b(mixer|mixing window|faders?)\\b", "mix", "the mixer (F9)" }, { L"\\b(piano ?roll|note editor)\\b", "roll", "the piano roll (F7)" },
            { L"\\b(play ?list|arrange(ment|r)?|timeline)\\b", "list", "the playlist (F5)" }, { L"\\b(channel ?rack|rack|step sequencer|drum machine)\\b", "rack", "the channel rack (F6)" },
            { L"\\b(vocal ?studio|vocals?|recorder)\\b", "voc", "the vocal studio (F8)" }, { L"\\bside.?chain\\b", "sc", "the Sidechain window" },
            { L"\\bsampler\\b", "smp", "the sampler" }, { L"\\b(browser|sound library|library)\\b", "browser", "the browser on the left" }, { L"\\bexport\\b", "export", "the Export menu" } };
        for (auto& [re, w, say] : windows)
            if (has (t, re))
            {
                r.act ({ { "do", "open" }, { "window", w } });
                r.say.add ("Here is " + String (say) + ".");
                return true;
            }
    }
    // --- patterns
    if (const auto m = match (raw, L"^(?:(?:make|create|add|start|new|give me)\\s+)?(?:an?\\s+)?(?:new|another|empty|blank)\\s+(?:empty\\s+|blank\\s+)?pattern(?:\\s+(?:called|named)\\s+(.+))?$"); ! m.isEmpty())
    {
        if (m[1].isNotEmpty())
            r.act ({ { "do", "newPattern" }, { "name", trimmedName (m[1]) } });
        else
            r.act ({ { "do", "newPattern" } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("An empty pattern is ready in the channel rack. Click squares to add hits, or tell me what to put in it.");
        return true;
    }
    if (has (t, L"^(rename|call|name) ") && ! has (t, L"\\b(to|as|into|pattern)\\b")) // "name the lead Hook"
    {
        const auto w = juce::StringArray::fromTokens (raw, " ", "\"");
        for (int i = w.size() - 1; i > 1; --i)
        {
            const auto who = w.joinIntoString (" ", 1, i - 1);
            const auto tg = targetsIn (who, S);
            if (tg.list.size() != 1 || besidesNames (who, S).isNotEmpty())
                continue;
            const auto name = trimmedName (w.joinIntoString (" ", i));
            r.act ({ { "do", "rename" }, { "channel", idOf (tg.list.front()) }, { "to", name } });
            r.say.add ("It's called " + name + " now.");
            return true;
        }
    }
    if (const auto m = match (raw, L"^(?:rename|call|name)\\s+(.+?)\\s+(?:to|as|into)\\s+(.+)$"); ! m.isEmpty() || has (t, L"^(call|name|rename) (this|the|it|my|current)\\b"))
    {
        auto what = m[1], to = m[2];
        if (m.isEmpty())
        {
            const auto n = match (raw, L"^(?:call|name|rename)\\s+((?:this|the|my|current|it)(?:\\s+current)?(?:\\s+pattern)?)\\s+(.+)$");
            what = n[1];
            to = n[2];
        }
        const auto name = trimmedName (to);
        if (name.isEmpty())
            return false;
        const auto tg = has (what, L"\\bpattern\\b") ? Targets() : targetsIn (what, S);
        if (tg.list.size() == 1)
            r.act ({ { "do", "rename" }, { "channel", idOf (tg.list.front()) }, { "to", name } });
        else if (const auto p = model::findPat (S, what.replace ("the ", "", true).replace ("pattern", "", true).trim()); js::truthy (p) && ! has (what, L"\\b(this|current|it)\\b"))
            r.act ({ { "do", "rename" }, { "pattern", js::get (p, "id") }, { "to", name } });
        else if (has (what, L"\\b(pattern|this|it)\\b"))
            r.act ({ { "do", "rename" }, { "pattern", js::get (model::curPat (S), "id") }, { "to", name } });
        else
            return false;
        r.say.add ("It's called " + name + " now.");
        return true;
    }
    const auto numbered = [&] (const String& text) // "pattern 2"
    {
        const auto n = match (text, L"\\bpattern (\\d+)\\b");
        const auto* pats = js::get (S, "patterns").getArray();
        return ! n.isEmpty() && pats != nullptr && n[1].getIntValue() >= 1 && n[1].getIntValue() <= pats->size() ? (*pats)[n[1].getIntValue() - 1] : juce::var();
    };
    if (has (t, L"^(copy|duplicate|clone|repeat|delete|remove|get rid of)\\b") && has (t, L"\\bpattern\\b") && ! has (t, L"\\b(from|in|on|to) (the|this|my) pattern\\b"))
    {
        const auto named = model::findPat (S, replaced (raw, L"^\\w+ (rid of )?|\\b(the|this|my|current|pattern)\\b", L" ").trim());
        const auto n = numbered (t);
        const auto p = js::truthy (named) && ! has (t, L"\\b(this|current|it)\\b") ? named : js::truthy (n) ? n : model::curPat (S);
        const auto name = js::get (p, "name").toString();
        const bool copy = has (t, L"^(copy|duplicate|clone|repeat)");
        if (! copy && js::get (S, "patterns").size() < 2)
        {
            r.say.add ("It's the only pattern, and a project needs one. Say \"clear the pattern\" to empty it.");
            return true;
        }
        r.act ({ { "do", copy ? "copyPattern" : "deletePattern" }, { "pattern", js::get (p, "id") } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add (copy ? "You're on a copy of " + name + " now, so you can change it without touching the first one." : "Deleted the pattern " + name + " and its clips in the playlist. Undo under this message brings it back.");
        return true;
    }
    if ((has (t, L"\\bpattern\\b") || cx.last.empty()) && has (t, L"^(make|set|change|extend|shorten|double|halve|turn)\\b") && has (t, L"\\b(pattern|it|this|loop)\\b") && has (t, L"\\b(longer|shorter|length|long|bars?|extend|shorten|double|halve|steps)\\b")
        && ! has (t, L"\\b(tempo|bpm|speed|time|chords?|melody|beat|song)\\b"))
    {
        const double was = js::toNumber (js::get (model::curPat (S), "len"));
        const auto bars = match (t, L"(\\d+) ?bars?"), steps = match (t, L"\\b(16|32|64)\\b");
        const bool shorter = has (t, L"\\b(shorter|shorten|halve)\\b");
        const double len = std::clamp (! bars.isEmpty() ? bars[1].getDoubleValue() * 16 : ! steps.isEmpty() ? steps[1].getDoubleValue() : shorter ? was / 2 : was * 2, 16.0, 64.0);
        r.act ({ { "do", "patternLength" }, { "length", len } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add (juce::exactlyEqual (len, was) ? "This pattern is already " + String (was / 16, 0) + (was > 16 ? " bars long, and a pattern can have up to 4." : " bar long, the shortest a pattern can be.")
                                                 : js::get (model::curPat (S), "name").toString() + " is " + String (std::ceil (len / 16), 0) + (len > 16 ? " bars" : " bar") + " long now" + (len > was ? ", with what was in it repeated." : "."));
        return true;
    }
    if (has (t, L"^(delete|remove|clear|empty|reset|erase|wipe|get rid of)( out| off| away)? ((everything|all( of)?( the)? (channels|sounds|instruments|tracks)?) ?(in|on|from|off) )?(the |my |this )?(whole |entire |full )?(channel ?)?rack( out| completely| entirely| totally)?$"
                  L"|^(delete|remove|erase|wipe|get rid of) (every (channel|instrument|track)|all( of)? ?(the |my )?(channels|instruments|tracks))$"))
    {
        const auto* chans = js::get (S, "channels").getArray();
        const int n = chans != nullptr ? chans->size() : 0;
        if (n == 0)
        {
            r.say.add ("The channel rack is empty already. Ask me for a beat, or press **+ Add channel**.");
            return true;
        }
        for (auto& c : *chans)
            r.act ({ { "do", "deleteChannel" }, { "channel", js::get (c, "id") } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("The channel rack is empty now: " + String (n) + (n == 1 ? " channel is" : " channels are") + " gone, with what " + (n == 1 ? "it" : "they") + " played. Undo under this message brings " + (n == 1 ? "it" : "them") + " back.");
        cx.last.clear();
        return true;
    }
    if (has (t, L"^(delete|remove|clear|reset|erase|wipe) (everything|it all|all|the (whole )?(project|song and everything))$|^(start (all )?over|start fresh|start from scratch|new project|new song|start a new (project|song)|reset)$"))
    {
        r.say.add ("To start over, open the Project menu and choose New. To empty only this pattern, say \"clear the pattern\"; to empty the playlist, say \"clear the playlist\".");
        return true;
    }
    if (const auto p = numbered (t); js::truthy (p) && has (t, L"^(go to|select|switch to|open|show|edit|pattern)\\b"))
    {
        r.act ({ { "do", "selectPattern" }, { "pattern", js::get (p, "id") } });
        r.act ({ { "do", "open" }, { "window", "rack" } });
        r.say.add ("You're on " + js::get (p, "name").toString() + " now.");
        return true;
    }
    if (const auto m = match (raw, L"^(?:go to|select|switch to|open|show|edit)\\s+(?:the\\s+)?(?:pattern\\s+(.+)|(.+?)\\s+pattern)$"); ! m.isEmpty())
        if (const auto p = model::findPat (S, (m[1] + m[2]).trim().unquoted()); js::truthy (p))
        {
            r.act ({ { "do", "selectPattern" }, { "pattern", js::get (p, "id") } });
            r.act ({ { "do", "open" }, { "window", "rack" } });
            r.say.add ("You're on " + js::get (p, "name").toString() + " now.");
            return true;
        }
    // --- into the song
    if (has (t, L"\\b(add|put|place|drop|stick|use)\\b.*\\b(pattern|it|this|that)\\b.*\\b(song|playlist|arrangement|timeline)\\b"))
    {
        // "put the chords pattern in the song": the one that is named, else the open one
        const auto called = match (raw, L"^\\w+ (?:the |my )?(.+?) pattern\\b");
        const auto named = called.isEmpty() ? juce::var() : model::findPat (S, called[1]);
        const auto p = js::truthy (named) ? named : js::truthy (numbered (t)) ? numbered (t) : model::curPat (S);
        const auto id = js::get (p, "id").toString();
        const double len = std::max (16.0, js::toNumber (js::get (p, "len")));
        // on the track it already has, after its last clip; else on the first free track
        int track = -1;
        double end = 0;
        std::set<int> used;
        if (const auto* clips = js::get (S, "clips").getArray())
            for (auto& k : *clips)
            {
                const int tr = static_cast<int> (js::toNumber (js::get (k, "t")));
                used.insert (tr);
                if (js::get (k, "p").toString() == id && (track < 0 || tr == track))
                {
                    track = tr;
                    end = std::max (end, js::toNumber (js::get (k, "s")) + model::clipLen (S, k));
                }
            }
        for (int i = 0; track < 0; ++i)
            if (used.count (i) == 0)
                track = i;
        const auto n = match (t, L"(\\d+) ?(times|x)\\b"), at = match (t, L"\\b(?:at|from|on) bar (\\d+)");
        const auto bars = match (t, L"\\bfor (\\d+) bars?\\b");
        const int times = ! n.isEmpty() ? std::clamp (n[1].getIntValue(), 1, 32) : ! bars.isEmpty() ? std::clamp (juce::roundToInt (bars[1].getIntValue() * 16 / len), 1, 32) : has (t, L"\\btwice\\b") ? 2 : 1;
        const int bar = ! at.isEmpty() ? std::max (1, at[1].getIntValue()) : static_cast<int> (std::ceil (end / 16)) + 1;
        r.act ({ { "do", "place" }, { "pattern", id }, { "track", track + 1 }, { "bar", bar }, { "repeat", times } });
        r.act ({ { "do", "mode" }, { "value", "song" } });
        r.act ({ { "do", "open" }, { "window", "list" } });
        r.say.add (js::get (p, "name").toString() + " is in the playlist from bar " + String (bar) + (times > 1 ? ", " + String (times) + " times in a row" : String()) + ". Press Space to hear the song.");
        return true;
    }
    // --- sidechain
    if (has (t, L"\\b(side.?chain(ed|ing)?|duck(s|ing)?|pump(s|ing)?)\\b"))
    {
        const auto parts = match (t, L"^(.*?)\\b(?:to|under|when|with|from|by|against)\\b(.*)$");
        auto what = targetsIn (parts.isEmpty() ? t : parts[1], S), src = targetsIn (parts.isEmpty() ? String() : parts[2], S);
        const bool off = has (t, offRe);
        if (what.list.empty() || what.all || what.drums)
        {
            r.act ({ { "do", "autoSidechain" }, { "on", ! off } });
            r.say.add (off ? "The auto sidechain is off." : "Everything melodic dips when the kick hits now. The Sidechain button next to the metronome opens its curve.");
            return true;
        }
        if (src.list.empty())
            src = targetsIn ("kick", S);
        if (src.list.empty() && ! off)
        {
            r.say.add ("There's no kick to duck under yet. Say \"add a kick\" first.");
            return true;
        }
        for (auto& c : what.list)
            if (off)
                r.act ({ { "do", "sidechain" }, { "channel", idOf (c) } });
            else if (idOf (c) != idOf (src.list.front()))
                r.act ({ { "do", "sidechain" }, { "channel", idOf (c) }, { "source", idOf (src.list.front()) }, { "amount", std::min (1.0, .6 + .2 * (amountOf (t) - 1)) } });
        cx.about (what);
        r.say.add (off ? "No more ducking on " + what.names() + "." : what.names().substring (0, 1).toUpperCase() + what.names().substring (1) + (what.list.size() > 1 ? " dip" : " dips") + " each time the " + nameOf (src.list.front()) + " plays.");
        return true;
    }
    // --- delete and clear
    if (has (t, L"^(clear|empty|wipe|reset|erase)\\b"))
    {
        if (has (t, L"\\b(playlist|arrangement|song|timeline)\\b"))
        {
            r.act ({ { "do", "clearSong" } });
            r.say.add ("The playlist is empty. Your patterns are still there.");
            return true;
        }
        auto tg = cx.resolve (t, false);
        const auto plays = [&S] (const juce::var& c, const juce::var& pat)
        {
            const auto cell = js::get (js::get (pat, "data"), idOf (c));
            const auto* st = js::get (cell, "steps").getArray();
            const auto* ns = js::get (cell, "notes").getArray();
            return (ns != nullptr && ! ns->isEmpty()) || (st != nullptr && std::any_of (st->begin(), st->end(), [] (auto& v) { return js::toNumber (v) > 0; }));
        };
        // (one that plays nothing here but does in another pattern: that one)
        if (tg.list.size() == 1 && ! plays (tg.list.front(), model::curPat (S)))
            if (const auto* pats = js::get (S, "patterns").getArray())
                for (auto& p : *pats)
                    if (plays (tg.list.front(), p))
                    {
                        r.act ({ { "do", "clear" }, { "channel", idOf (tg.list.front()) }, { "pattern", js::get (p, "id") } });
                        cx.about (tg);
                        r.say.add ("Cleared the " + nameOf (tg.list.front()) + " in the pattern " + js::get (p, "name").toString() + ". Say \"undo\" to get it back.");
                        return true;
                    }
        if (has (t, L"\\b(pattern|everything|steps|notes)\\b") && (! tg.any() || tg.master || tg.all || has (t, L"^\\w+( out)?( all of)? (this|the|my|the whole|this whole|the current) (pattern|beat|loop)$")))
            tg = targetsIn ("everything", S);
        if (tg.list.empty())
            return false;
        for (auto& c : tg.list)
            if (js::get (c, "type").toString() != "vocal")
                r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
        cx.about (tg);
        r.say.add ("Cleared " + tg.names() + " in this pattern.");
        return true;
    }
    if (has (t, L"^(delete|remove|get rid of|take (out|away|off)|lose|throw (out|away)|cut out|drop the|leave out|erase)\\b") && ! has (t, L"\\b(octaves?|semi.?tones?|volume|reverb|delay|echo|drive|distortion|swing|highs|lows|mids|low ?end|from the)\\b"))
    {
        auto tg = cx.resolve (t, false);
        if (tg.drums && besidesNames (replaced (t, L"^\\w+|\\b(rid of|out|away|off|all|from|this|pattern|beat|please)\\b", L" "), S).isEmpty())
        {
            for (auto& c : tg.list)
                r.act ({ { "do", "clear" }, { "channel", idOf (c) } });
            r.act ({ { "do", "open" }, { "window", "rack" } });
            cx.about (tg);
            r.say.add ("The drums play nothing in this pattern now. Their channels are still in the rack; say \"remove the kick\" and so on to delete one, or \"undo\".");
            return true;
        }
        if (tg.all || tg.master || tg.drums || tg.list.empty())
        {
            if (tg.missing.isNotEmpty())
            {
                r.say.add ("There's no " + soundNameOf (tg.missing).toLowerCase() + " in this project.");
                return true;
            }
            return false;
        }
        if (has (t, L"\\b(out of|from|in|off|during|for) (the |my )?((intro|outro|verse|chorus|hook|bridge|drop|break ?down|beginning|start|ending)|(first|last|opening) (\\d+ |few |couple of )?bars?)\\b"))
            return false; // (out of a part of the song, not out of the project)
        if (const auto more = besidesNames (replaced (t, L"^(delete|remove|get rid of|take|lose|throw|cut|drop|leave|erase)\\b( (out|away|off))?|\\b(out|away|off|them|these|those|both|it|of|channels?|tracks?|completely|entirely|altogether|all|again|also|too|both|from|project|rack|beat|sounds?|instruments?|one|please|now|just)\\b", L" "), S); more.isNotEmpty())
        {
            // "delete the bar with the odd note in the lead" isn't a wish to lose the lead
            r.say.add ("I'm not sure what to take out (\"" + more + "\"?), so I've left it alone. \"Remove " + tg.names() + "\" deletes the channel, \"clear " + tg.names() + "\" empties it, and \"delete the last note of " + tg.names() + "\" takes out a bit.");
            return true;
        }
        for (auto& c : tg.list)
            r.act ({ { "do", "deleteChannel" }, { "channel", idOf (c) } });
        r.say.add ("Removed " + tg.names() + ". Undo under this message brings " + (tg.list.size() > 1 ? "them" : "it") + " back.");
        cx.last.clear();
        return true;
    }
    // --- another sound on a channel
    {
        auto m = match (t, L"^(?:change|swap|switch|replace|turn|exchange|trade|convert|transform)\\s+(?:out\\s+)?(.+?)\\s+(?:to|with|for|into)\\s+(.+)$");
        if (m.isEmpty())
            m = match (t, L"^make\\s+(.+?)\\s+(?:sound like|into|play|be|an?)\\s+(.+)$");
        String what = m[1], to = m[2];
        if (m.isEmpty())
            if (const auto u = match (t, L"^(?:use|try|put)\\s+(.+?)\\s+(?:for|on|instead of|as)\\s+(?:the |my )?(.+)$"); ! u.isEmpty())
            {
                what = u[2];
                to = u[1];
            }
        // ("put some reverb on the lead" isn't swapping it for a Reverb Clap)
        const bool effect = has (to, L"^(?:(?:some|more|a|the|a (?:bit|little|touch|lot) of|lots of|less|no|light|heavy|big|long|short|nice|\\w+y) )*(?:reverb|delay|echo|distortion|drive|saturation|width|swing|eq|compression|bass boost|glide|effects?)$");
        if (to.isNotEmpty() && ! effect && ! has (what, L"^(me|an?|some)\\b") && ! has (to, L"\\b(the same|together|\\d+ ?%|percent|every|octaves?|semi.?tones?|higher|lower|beats?|steps?|\\d+th|notes?|times?|bars?|left|right|centre|center|middle|louder|quieter|faster|slower|bit|chords?|melody|bpm)\\b"))
        {
            auto tg = cx.instead ? *cx.instead : targetsIn (what, S);
            if (tg.list.empty() && has (what, itRe))
                tg = cx.resolve (what, true);
            if (tg.list.size() == 1 && js::get (tg.list.front(), "type").toString() != "vocal")
            {
                const auto snd = soundFor (to);
                if (snd.isEmpty())
                    return noSound (to);
                r.act ({ { "do", "sound" }, { "channel", idOf (tg.list.front()) }, { "sound", snd } });
                cx.about (tg);
                r.say.add ("The " + nameOf (tg.list.front()) + " plays " + soundNameOf (snd) + " now. Its notes are the same.");
                return true;
            }
        }
    }
    // --- a new channel
    if (const auto m = match (t, L"^(?:add|insert|include|introduce|bring in|put in|put|throw in|load|get me|give me|find me|i need|i want|need|want|get|use|try)\\s+(?:in\\s+)?(?:me\\s+)?(?:(an?|some|another|the|more|new)\\s+)?(.+)$"); ! m.isEmpty())
    {
        auto what = replaced (m[2], L"\\b(to|on|in) (the |this |my )?(song|beat|project|rack|channel rack|mix|track|pattern)\\b|\\b(before|after|at|into|under|during|from) (the |every |each |bar )?\\w+( bars?)?$", L" ").trim();
        what = replaced (what, L"\\b(kick|bass|snare|steel|log|tom) ?drums?\\b", L"$1").trim(); // (one drum, not drums)
        if (has (what, L"^(new )?(sampler|sample channel)( channel)?$"))
        {
            r.act ({ { "do", "sampler" } });
            r.say.add ("A sampler channel is in the rack. Load a sound into it, or drop an audio file on it.");
            return true;
        }
        if (has (what, L"\\b(effects?|fx) (to|on|for)\\b|^(effects?)$"))
        {
            r.say.add ("Which one? I can turn up reverb, delay, drive or stereo width: say \"more reverb on the lead\". All of a channel's effects are on its strip in the mixer (F9).");
            return true;
        }
        // (a change to what is there: "make the pad wider", "add some delay to the clap")
        if ((m[1] == "the" && has (t, L"^(make|get|need|want|i need|i want)\\b"))
            || has (what, L"\\b(delay|reverb|echo|distortion|drive|saturation|width|stereo|swing|eq|lows|mids|highs|treble|low ?end|top ?end|bass (to|on|in)|sparkle|warmth|volume|glide|punch|attack|release|louder|quieter|wider|"
                          L"narrower|brighter|darker|softer|shorter|longer|tighter|warmer|slower|faster|higher|deeper|sidechain)\\b"))
            return false;
        if (has (what, L"\\b\\d+ (bars?|beats?|octaves?|steps?|patterns?|semi.?tones?)\\b")) // ("add 4 bars" is no sound)
            return false;
        // (what is written rather than added: the makers' work)
        if (has (what, L"\\b(beats?|grooves?|rhythm|drums?|patterns?|chords?|progression|harmony|melod(y|ies)|bass ?lines?|riffs?|hooks?|arp(eggio)?s?|tune|song|loop|idea|variation|fill|vocals?|energy|bounce|effects?|automation|channel|instrument|sounds?|everything|something)$"))
            return false;
        if (has (what, L"^(bass|melody|lead)$") && m[1] != "another" && m[1] != "new")
            return false;
        if (what.length() < 2 || juce::StringArray::fromTokens (what, " ", "").size() > 5)
            return false;
        auto snd = soundFor (what);
        // ("a kick", "another snare": a good one, not always the same plain one)
        if (const auto* s = model::SoundCatalog::builtIn().find (snd);
            s != nullptr && has (what, L"^((new|another|other|different|random|cool|nice|good|better|sick|crazy|interesting|fresh|extra|second) )*(kick|snare|clap|rim|hi.?hat|hat|closed (hi.?)?hat|open (hi.?)?hat|tom|cymbal|bass|sub bass|808|lead|synth|synth lead|pad|pluck|keys)( ?drum| sound| instrument)?s?$"))
        {
            auto good = goodSounds (s->cat);
            if (const auto* chans = js::get (cx.S, "channels").getArray())
                for (auto& c : *chans)
                    good.removeString (js::get (c, "type").toString());
            if (! good.isEmpty())
                snd = good[rnd.nextInt (good.size())];
        }
        if (snd.isEmpty())
            return t.startsWith ("add") || t.startsWith ("load") || t.startsWith ("find") ? noSound (what) : false;
        r.act ({ { "do", "addChannel" }, { "sound", snd } });
        const auto* s = model::SoundCatalog::builtIn().find (snd);
        r.say.add ("Added " + soundNameOf (snd) + " to the channel rack. " + (s != nullptr && s->kind == "drum" ? "Click its squares, or tell me when it should hit (\"on beats 2 and 4\")."
                                                                                                                : "Open the piano roll (F7) to give it notes, or say \"write a melody on " + soundNameOf (snd).toLowerCase() + "\"."));
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// answers: about the project, about the sounds, about words, and about what to do
String capital (const String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

const std::vector<std::pair<const wchar_t*, const char*>>& glossary()
{
    static const std::vector<std::pair<const wchar_t*, const char*>> g {
        { L"bpm|tempo|beats per minute", "BPM is beats per minute: how fast the song is. Hip hop sits around 80 to 95, house around 120 to 128, trap around 130 to 150 (felt at half that) and drum and bass around 170 to 176. Say \"set the tempo to 140\" to change it." },
        { L"(a )?(key|musical key)", "The key is the home note and scale a song is built from, such as A minor. Notes from the key sound right together. Say \"set the key to F minor\" and the piano roll lights up the notes that fit." },
        { L"(a )?scale", "A scale is the set of notes a key uses. Major sounds happy, minor sounds sad or serious, dorian is minor with a hopeful touch, phrygian is dark, and pentatonic (five notes) is hard to get wrong." },
        { L"(a )?chords?", "A chord is several notes at once, usually three: a root, a third and a fifth. A minor is A, C and E. Say \"chords in A minor\" and I'll write a progression." },
        { L"(a )?(chord )?progression", "A progression is a row of chords that repeats, often four. The same four chords carry whole songs. Say \"chords in D minor\", or name them: \"chords Am F C G\"." },
        { L"(a )?(melody|lead|top ?line|hook|riff)", "The melody is the line you'd hum. Keep it to a few notes from the key, repeat it, and change its ending. Say \"write a melody\" for an idea." },
        { L"(an )?arpeggio|arp", "An arpeggio plays a chord's notes one after another instead of together. Say \"make an arp in A minor\"." },
        { L"(an? )?808s?", "An 808 is a deep, long bass drum from the Roland TR-808, played as a bass line in trap and hip hop. Turn up Glide on its channel to make its notes slide." },
        { L"(the )?groove", "Groove is how loosely the hits sit around the beat. The Groove menu in the channel rack sets it for a pattern, or say \"make it more human\"." },
        { L"reverb", "Reverb is the sound of a room around something. A little puts it in a space, a lot pushes it far away. Keep it off the kick and bass. Try \"more reverb on the lead\"." },
        { L"delay|echo", "Delay repeats a sound like an echo, in time with the song. It fills gaps after vocals and melodies. Try \"add delay to the lead\"." },
        { L"(an? )?eq|equali[sz](er|ation)|equali[sz]er", "EQ turns ranges of a sound up or down: lows (boom), mids (body), highs (sparkle). Cutting lows from everything except the kick and bass clears up most mixes. Each strip in the mixer (F9) has one." },
        { L"(a )?compress(ion|or)", "Compression turns down the loudest moments so the rest can come up, which makes a sound steadier and closer. Vocals nearly always have some; it's in the vocal studio's chain." },
        { L"side.?chain(ing)?|ducking", "Sidechain dips one sound when another plays, usually the bass when the kick hits, so both are heard. It's also the pumping of house music. Try \"sidechain the bass to the kick\"." },
        { L"(a )?(clipper|limiter)|clipping", "Clipping is what happens when a signal is louder than it can be: the tops are cut off and it distorts. The clipper on the Master strip does it gently on purpose, which makes a song louder." },
        { L"saturation|distortion|drive|overdrive", "Drive bends the wave and adds overtones: a little warms a sound and helps a bass be heard on small speakers, a lot distorts it. Try \"add some drive to the bass\"." },
        { L"swing|shuffle", "Swing delays every second step a little, so a beat bounces instead of marching. Try \"more swing\"." },
        { L"velocity", "Velocity is how hard a note is hit. Varying it makes a beat sound played. Scroll over a lit step, or drag the stems under the notes in the piano roll." },
        { L"quanti[sz](e|ing|ation)", "Quantizing moves notes onto the grid so they're exactly in time. It's under Tools in the piano roll." },
        { L"(a )?pattern", "A pattern is a short loop: a drum beat, a bass line or both. You build a song by placing patterns in the playlist (F5)." },
        { L"(the )?playlist|(the )?arrangement|arranging", "The playlist (F5) is where the song is put together: patterns are placed on a timeline, left to right." },
        { L"(a )?channel|(the )?channel rack", "A channel is one sound: a kick, a piano, a sample. The channel rack (F6) lists them, with a row of steps for each." },
        { L"(the )?mixer|mixing|a mix", "Mixing is balancing the sounds: levels first, then panning, EQ and effects. The mixer (F9) has a strip for every channel." },
        { L"mastering|(a )?master", "Mastering is the last step: making the finished mix as loud and balanced as other songs. The Master strip in the mixer has the clipper, width and final volume." },
        { L"(a )?sampler|sampling|(a )?sample", "A sample is a recorded sound. The sampler plays one as an instrument: trim it, tune it, chop it into slices. \"Save to new channel\" keeps the result as a sound of its own." },
        { L"(a )?loop", "A loop is a piece that repeats. Patterns loop by themselves; drag across the ruler in the playlist to loop part of the song." },
        { L"automation", "Automation changes a knob over time, such as a filter that opens before the drop. Right-click a knob and choose \"Automate in the playlist\"." },
        { L"panning|pan", "Panning places a sound left or right. Keep the kick, bass and vocal in the middle and spread the rest. Try \"pan the hats right a bit\"." },
        { L"(an? )?(octave|semi.?tone)", "A semitone is one key on the piano to the next. Twelve of them make an octave: the same note, higher. Try \"tune the lead up an octave\"." },
        { L"(a )?(time signature|bar|measure)s?", "A bar is four beats here, or 16 steps in the channel rack. Most sections of a song last 4, 8 or 16 bars." },
        { L"(a )?(filter|low.?pass|high.?pass|cut.?off)", "A filter removes part of a sound: a low-pass takes away the highs and makes it darker, a high-pass takes away the lows. The Tone knob on a channel is one, and the sampler has a fuller one." },
        { L"(an )?envelope|adsr|attack|release|sustain", "An envelope is how a note grows and dies: attack (how fast it starts), decay and sustain (what it does while held), release (how long it fades after you let go)." },
        { L"(a )?glide|portamento|slides?", "Glide lets notes slide into each other instead of stepping. It works on notes that touch or overlap. Try \"glide on the 808\"." },
        { L"latency|buffer size|asio", "Latency is the time between playing a key and hearing it. It's set by the audio engine's buffer: smaller is quicker, larger is safer against crackling. It's in Settings under Audio." },
        { L"(a )?(vst|plug.?ins?)", "A VST3 plug-in is an instrument or effect made by someone else that runs inside Beatbench." },
        { L"midi", "MIDI is notes without sound: which key, when and how hard. A MIDI keyboard plays Beatbench's sounds, and a MIDI file brings in a song's notes." },
        { L"(a )?(stem|bounce|render)s?", "Rendering (or bouncing) turns the project into an audio file. Export in the toolbar does that." },
        { L"(a )?drop", "The drop is where the full beat comes in after a build-up. Taking the drums out for a bar just before makes it hit harder." },
        { L"(a )?(bridge|verse|chorus|intro|outro)s?", "Songs are built in sections: an intro, verses that tell the story, a chorus that repeats, a bridge that breaks it up, and an outro. Eight bars each is a good start." },
    };
    return g;
}

const std::vector<std::pair<const wchar_t*, const char*>>& advice()
{
    static const std::vector<std::pair<const wchar_t*, const char*>> a {
        { L"\\b(delete|remove|get rid of)\\b.*\\b(channel|sound|instrument|track)\\b", "Right-click the channel in the channel rack (F6) and choose Delete, or tell me: \"remove the pad\". Undo brings it back." },
        { L"\\b(connect|set ?up|use|add|link|log ?in)\\b.*\\b(claude|gemini|ai|api|key|provider|model|chat ?gpt)\\b", "Open Settings, Assistant, pick a provider (Gemini has a free key, Claude needs an API key, or a model on your own computer) and paste the key there. It is kept in Windows Credential Manager. Don't type a key into this chat." },
        { L"\\b(mudd?y|mud|boomy|unclear|messy)\\b", "Mud is too many sounds in the lows. In the mixer (F9), turn the EQ's low band down on everything except the kick and bass, and take the reverb off both. You can also tell me: \"cut the lows on the pad\"." },
        { L"\\b(too quiet|loud enough)\\b", "I can't hear it, but your ears can: turn the volume low and check that the kick, the snare and the lead are still there. If one isn't, tell me: \"turn up the drums\"." },
        { L"\\b(chords?|progressions?)\\b", "Four that always work: **Am F C G** (wistful), **C G Am F** (bright), **Dm G C Am** (jazzy) and **Fm C# G# D#** (dark). Say \"chords Am F C G\" to hear one, or \"sad chords in E minor\" and I'll pick." },
        { L"\\b(too loud|clipp?ing|in the red|peaking)\\b", "The meter on the Master strip in the mixer (F9) tells: if it goes into the red, turn the loudest channels down rather than the master. Or tell me which one it is: \"the kick is too loud\"." },
        { L"\\bkey\\b", "Pick one that suits the singer or your samples; if there are none, A minor and F minor are common for dark songs, C major and G major for bright ones. Say \"set the key to F minor\" and the piano roll shows its notes." },
        { L"\\b(loud(er)?|loudness|as loud)\\b", "Say \"master my song\", or open the mixer (F9), choose Master and press Finish the song. Beatbench listens to the whole song, sets its tone and brings it to the loudness of released songs, without crackle. Turning everything up yourself only makes it distort." },
        { L"\\b(punch(y|ier)?|hit(s)? hard(er)?|knock|slap)\\b", "To make drums hit: pick a stronger sample first, layer a clap on the snare, sidechain the bass to the kick, and leave space around the hits. A little drive on the drums helps. Try \"sidechain the bass to the kick\"." },
        { L"\\b(professional|pro|better|good|nice|cleaner|quality)\\b", "What helps most, in order: good sounds, few of them, a clear balance (kick, bass and lead loudest), lows only in the kick and bass, some width on pads, and a change every 4 or 8 bars. Listen next to a song you like at the same volume." },
        { L"\\b(empty|bare|full(er)?|thin|missing|boring|repetitive|same|bland|dry)\\b", "To fill a thin beat: add a pad playing the chords quietly, a counter melody an octave up, a shaker on the offbeats, and some reverb on the melody. If it feels repetitive, take something out for a bar every eight." },
        { L"\\b(crackl|click(s|ing)|pops?|popping|bit.?crush|distort(ed|s|ing)?|glitch|stutter|crunchy)", "Crackling usually means the computer can't keep up: open Settings, Audio, and choose the Stable engine, and close games and browsers. If only one sound distorts, its channel or the Master is too loud." },
        { L"\\b(stuck|ideas?|inspir|writer'?s block|start(ed)?|begin)\\b", "Start with whatever comes easiest and loop it: say \"make me something\" for a full loop, change the sounds until it feels like yours, then mute parts to find what matters. Limits help: four sounds, one key." },
        { L"\\bpattern (longer|shorter)|length of (a|the|my) pattern|pattern length\\b", "The length box at the top of the channel rack (F6) sets it: one, two or four bars. Or say \"make this pattern longer\"." },
        { L"\\b(finish|arrange|structure|full song|whole song|longer)\\b", "To turn a loop into a song: copy it across 32 bars in the playlist (F5), then take things away. Intro without drums, verse without the melody, everything in the chorus. Say \"make a song\" to see an example." },
        { L"\\b(vocals?|voice|sing(ing)?|rap(ping)?) (sound|sit|better|clear)", "For clear vocals: record close to the mic with the count-in on so noise cancel learns the room, turn on auto-tune lightly, then a little compression and reverb. Turn the melody down while someone sings." },
        { L"\\b(mix|balance)\\b", "The quick way: say \"mix it for me\" and Beatbench listens to every channel and balances them. By hand, mix in this order: pull every fader down, bring up the kick, then the bass, then the vocal or melody, then the rest until you just notice each one. Then pan, then EQ out lows you don't need, then reverb." },
    };
    return a;
}

String list (const juce::StringArray& a, int limit = 8)
{
    auto b = a;
    b.removeRange (limit, std::max (0, b.size() - limit));
    return b.joinIntoString (", ") + (a.size() > limit ? " and " + String (a.size() - limit) + " more" : String());
}

std::optional<LocalReply> answer (const String& t, const juce::var& S)
{
    const auto say = [] (const String& s) { return std::optional<LocalReply> (LocalReply { s, {} }); };
    const auto* chans = js::get (S, "channels").getArray();
    const auto* pats = js::get (S, "patterns").getArray();

    if (auto a = partAnswer (t, S))
        return a;
    // --- small talk
    if (has (t, L"^(hi|hey|hello|yo|sup|hiya|howdy|good (morning|afternoon|evening)|what'?s up|wassup)( there| beatbench| man| dude| bro)?[!. ]*$"))
        return say ("Hi! Tell me what you'd like: \"make a trap beat\", \"add a real piano\", \"more reverb on the lead\". Or ask how something works.");
    if (has (t, L"^(thanks?|thank you|thx|ty|cheers|nice( one)?|cool|great|awesome|perfect|good job|well done|love it|sick|dope|amazing|lit|fire)( (so|very) much| a lot| man| bro| you)?[!. ]*$"))
        return say ("You're welcome. What's next: a bass line, a melody, or a second pattern?");
    if (has (t, L"^(bye|goodbye|see (you|ya)|later|good ?night)\\b"))
        return say ("See you. Your work is saved automatically; Ctrl+S keeps it as a file of its own.");
    if (has (t, L"\\b(who|what) are you\\b|\\bare you (an? )?(ai|bot|robot|real|human)\\b"))
        return say ("I'm Beatbench's built-in helper. I work on this computer without the internet: I know a lot of phrases, but I'm not an AI model. For free conversation, connect one in Settings, Assistant.");
    if (has (t, L"\\b(what (can|do) (you|u|i) (do|say|ask|know|help|understand)|what (commands|things)|list (of )?commands|commands|what are (your|the) (commands|options)|how do(es)? (you|this|the (assistant|helper)) work|how do i use you)\\b|^(help|help me|menu|\\?)[!. ]*$"))
        return say ("Here is what I understand. Several at once works too (\"add a flute and make it quieter\").\n\n"
                    "**Learn:** teach me to make a house beat (a tutorial: you do it, I show where)\n"
                    "**Write:** make a drill beat, chords in D minor, chords Am F C G, a sad piano melody, a bass line, an arp, make me something, make a song\n"
                    "**In the style of:** a beat like Metro Boomin, make it sound like Blinding Lights. Or give me a song: drop its file here, or play it and press Listen\n"
                    "**Change:** change the lead, change the lead up, change the ending, make the melody simpler, busier or higher, reverse it, add a harmony, make the bass follow the chords, copy the lead to the pad\n"
                    "**Drums:** kick on every beat, snare on 2 and 4, hats on the offbeats, a hat roll at the end, add a drum fill, fewer kicks, trap hats, change the drums\n"
                    "**Sounds:** add a real violin, change the lead's sound, a softer pad, swap the clap for a snare, remove the pad, rename the lead to Hook, what flutes do you have?\n"
                    "**Mix:** polish it, make it fuller, layer the lead with strings, the bass is too loud, mute the hats, more reverb on the lead, pan the hats right, make the pad darker, tune the lead up an octave, sidechain the bass to the kick\n"
                    "**Mood:** make it sadder, darker, happier, dreamier or more chill, turn it into drill\n"
                    "**Song:** arrange it into a song, add an intro, add a drop, make it 3 minutes long, tempo 140, faster, key of F minor, more swing, put this pattern in the song 4 times, loop bars 5 to 8, fade out, play, stop, undo\n"
                    "**Ask:** where is the mixer, what is sidechain, why is my mix muddy, what's the tempo, what should I add next?\n"
                    "**Then go on:** a bit more, too much, again, same for the bass, not like that, undo the last 3 changes");

    // --- the project
    const bool q = has (t, L"^(what|which|how|is|are|do|does|tell me|show me|list|am)\\b");
    if (q && has (t, L"\\b(what('?s| is| are)|which|tell me|how fast|current)\\b.*\\b(tempo|bpm|fast|speed)\\b") && ! has (t, L"\\b(what (is|are|does|'s) (a |the )?(tempo|bpm)( mean)?$)|how (do|can) i\\b"))
        return say ("The tempo is " + String (js::toNumber (js::get (S, "bpm"))) + " BPM. Say \"set the tempo to 128\", \"faster\" or \"slow it down a bit\".");
    if (q && has (t, L"\\b(what|which|tell me)\\b.*\\b(key|scale)\\b.*\\b(in|this|song|current|my|using|on|are we)\\b"))
    {
        const auto sc = js::get (S, "scale").toString();
        const auto heard = songKey (S);
        return say (sc == "off" || sc.isEmpty() ? heard.known ? "No key is set, but your notes fit " + model::noteNames()[static_cast<size_t> (heard.root)] + " " + heard.scale + ", so I write in that. Say \"set the key to C major\" to pick one."
                                                              : String ("No key is set, so I use A minor when I write. Say \"set the key to C major\" to pick one.")
                                                : "The song's key is " + model::noteNames()[static_cast<size_t> (static_cast<int> (js::toNumber (js::get (S, "key"))) % 12)] + " " + sc + ".");
    }
    if (q && has (t, L"\\b(how many|what|which|list)\\b.*\\b(channels?|instruments?|tracks?)\\b.*\\b(have|there|are|in|using|got|my)\\b") && chans != nullptr && ! has (t, L"\\b(how do|what is|what are) (a |an )?channels?$"))
    {
        juce::StringArray n;
        for (auto& c : *chans)
            n.add (nameOf (c));
        return say ("There " + String (n.size() == 1 ? "is 1 channel" : "are " + String (n.size()) + " channels") + ": " + list (n, 20) + ".");
    }
    if (q && has (t, L"\\b(how many|which|what|list)\\b.*\\bpatterns\\b") && pats != nullptr && ! has (t, L"\\bhow do i\\b"))
    {
        juce::StringArray n;
        for (auto& p : *pats)
            n.add (js::get (p, "name").toString());
        return say ("There " + String (n.size() == 1 ? "is 1 pattern" : "are " + String (n.size()) + " patterns") + ": " + list (n, 20) + ". You're on " + js::get (model::curPat (S), "name").toString() + ".");
    }
    if (has (t, L"\\bhow long is\\b.*\\b(song|track|it|this)\\b|\\b(song|track) length\\b"))
    {
        const double steps = model::songLen (S), sec = steps * model::stepSec (S);
        return say ("The song is " + String (juce::roundToInt (steps / 16)) + " bars, which is " + String (static_cast<int> (sec) / 60) + ":" + String (static_cast<int> (sec) % 60).paddedLeft ('0', 2) + " at this tempo.");
    }
    // --- the sounds there are
    if (const auto m = match (t, L"^(?:what|which|do you have|have you got|are there|is there|got|list|show me)(?: kinds? of| sorts? of)?(?: any| all| the| an?| some)?\\s+(.+?)(?:\\s+(?:sounds?|samples?|instruments?))?(?:\\s+(?:do you have|are there|have you got|can i use|do we have|in (?:the )?(?:library|browser)|is there))?[?. ]*$");
        ! m.isEmpty() && (has (t, L"\\b(do you have|are there|have you got|can i use|is there|got|list|do we have)\\b") || has (t, L"\\bsounds?\\b")))
    {
        const auto what = replaced (m[1], L"\\b(sounds?|samples?|instruments?|real|good|nice)\\b", L" ").trim();
        juce::StringArray n;
        if (what.length() > 2 && ! has (what, L"\\b(way|button|knob|setting|shortcut|option|mode)\\b"))
            for (auto* s : model::SoundCatalog::builtIn().search (what, 30, has (t, L"\\b(real|live|acoustic|organic)\\b") ? model::SoundNature::organic : model::SoundNature::all))
                n.addIfNotAlreadyThere (s->name);
        if (! n.isEmpty())
            return say ("For \"" + what + "\" there is " + list (n, 10) + ". Say \"add " + n[0].toLowerCase() + "\", or search the browser on the left to hear them.");
    }
    // --- what next
    if (has (t, L"\\bwhat (should|could|can|do) i (add|do|make|try|put)( next| now| here| in)?|what'?s (next|missing)|what (does|is) (it|this|my (beat|song)) (need|missing)|any (ideas|suggestions)|suggest\\b|(give me|need|got|want) (some |any |an |more )?(ideas?|suggestions?|inspiration)|i'?m stuck|inspire me|out of ideas|what (would|should) (you|we|i) (change|add|do|improve)|no idea what to do|don'?t know what to (do|add)"))
    {
        const auto hasKind = [&] (std::initializer_list<const char*> cats)
        {
            if (const auto* cs = js::get (S, "channels").getArray())
                for (auto& c : *cs)
                    for (auto* k : cats)
                        if (catOf (c) == k)
                        {
                            const auto cell = js::get (js::get (model::curPat (S), "data"), idOf (c));
                            if (js::get (cell, "notes").size() > 0)
                                return true;
                            if (const auto* st = js::get (cell, "steps").getArray())
                                for (auto& v : *st)
                                    if (js::toNumber (v) > 0)
                                        return true;
                        }
            return false;
        };
        if (! hasKind ({ "Kicks", "Snares", "Claps", "Hats" }))
            return say ("This pattern has no drums yet. Say \"make a house beat\", or \"kick on every beat\" to build one yourself.");
        if (! hasKind ({ "Bass", "808s" }))
            return say ("The drums are there; a bass line is the natural next step. Say \"write a bass line\".");
        if (! hasKind ({ "Pads", "Keys", "Chords & Stabs" }))
            return say ("You have drums and bass. Chords would give it a mood: say \"sad chords on piano\" or \"dreamy chords\".");
        if (! hasKind ({ "Leads", "Plucks", "Mallets & Bells", "Strings & Brass" }))
            return say ("Drums, bass and chords are there. Now something to hum: say \"write a melody on flute\".");
        return say ("The loop is complete, so make it a song: say \"put this pattern in the song 4 times\", make a second pattern without the drums, and switch between them. Small changes every eight bars keep it alive.");
    }
    if (has (t, L"\\bdifference between\\b.*\\bpattern\\b|\\bpatterns? (vs|or) (a )?songs?\\b"))
        return say ("A pattern is a short loop, like a drum beat. The song is the playlist (F5), where patterns are placed one after another. In Pattern mode Play repeats the pattern you're on; in Song mode it plays the playlist.");
    // --- keys: the notes and chords that fit
    if (const auto m = match (t, (std::wstring (L"\\b(notes?|chords?)\\b.*\\b([a-g])\\s?(#|sharp|b|flat)?\\s*") + scaleWords + L"\\b").c_str()); ! m.isEmpty() && has (t, L"^(what|which|tell me|show me|list)\\b"))
        if (const auto k = keyOf (m[2], m[3]))
        {
            const auto scale = scaleNamed (m[4]);
            const auto* st = model::scaleSteps (scale);
            const auto key = model::noteNames()[static_cast<size_t> (*k)] + " " + scale;
            if (st != nullptr && m[1].startsWithIgnoreCase ("note"))
            {
                juce::StringArray n;
                for (int s : *st)
                    n.add (model::noteNames()[static_cast<size_t> ((*k + s) % 12)]);
                return say ("The notes of " + key + ": **" + n.joinIntoString (", ") + "**. Say \"set the key to " + key + "\" and the piano roll lights them up.");
            }
            if (st != nullptr && st->size() == 7)
            {
                juce::StringArray n;
                for (size_t d = 0; d < 7; ++d)
                {
                    const auto at = [&] (size_t i) { return (*st)[i % 7] + 12 * static_cast<int> (i / 7); };
                    const int third = at (d + 2) - at (d), fifth = at (d + 4) - at (d);
                    n.add (model::noteNames()[static_cast<size_t> ((*k + at (d)) % 12)] + (fifth == 6 ? "dim" : fifth == 8 ? "aug" : third == 3 ? "m" : ""));
                }
                return say ("These chords fit " + key + ": **" + n.joinIntoString (", ") + "**. Say \"chords " + n[0] + " " + n[5] + " " + n[2] + " " + n[6] + "\" to hear four of them.");
            }
        }
    if (has (t, L"^(what|which|list) (the )?(sounds|instruments|samples)\\b.*\\b(i|my|this|we|song|project|using|used)\\b"))
    {
        juce::StringArray n;
        if (const auto* all = js::get (S, "channels").getArray())
            for (auto& c : *all)
                n.add (nameOf (c) + ": " + (js::get (c, "type").toString() == "vocal" ? String ("vocals") : soundNameOf (js::get (c, "type").toString())));
        return say ("Your channels and their sounds: " + n.joinIntoString (", ") + ".");
    }
    if (const auto m = match (t, L"\\bhow (?:do|can|should) (?:i|you|we) (?:make|build|add|do|create|write) (?:an? |the |some |good |better )*(drops?|build.?ups?|intros?|outros?|break ?downs?|choruse?s?|verses?|bridges?)$"); ! m.isEmpty())
    {
        const auto w = m[1].trimCharactersAtEnd ("s");
        return say ((w.startsWith ("drop")    ? String ("A drop works because of what comes before it: take the kick and bass out for 4 bars, let a roll or riser build, leave half a beat of silence, then bring everything in at once.")
                     : w.startsWith ("build") ? String ("A build-up gets faster and louder over 4 or 8 bars: a snare on every beat, then every half beat, then every step, with the bass gone and the highs opening up.")
                     : w.startsWith ("intro") ? String ("An intro shows one idea and holds back the drums: the chords or the melody alone for 4 or 8 bars.")
                     : w.startsWith ("outro") ? String ("An outro takes things away in the opposite order: melody first, then drums, and the chords ring out.")
                     : w.startsWith ("break") ? String ("A breakdown drops the drums and bass for 4 or 8 bars so the melody can breathe, and what follows hits harder.")
                     : w.startsWith ("chor")  ? String ("A chorus is the fullest part: all the drums, the bass, the chords and your best melody, 8 bars long.")
                                              : String ("A verse is thinner than the chorus: drums, bass and chords, with room for a voice."))
                    + " Say \"add " + (w.startsWith ("intro") || w.startsWith ("outro") ? "an " : "a ") + w + "\" and I'll put one in the playlist from what you have.");
    }
    if (has (t, L"^(change|switch|fix) (the |this )?(vibe|mood|feel|feeling|genre|style)$"))
        return say ("Which way? Say \"make it darker\", \"happier\", \"dreamier\", \"more chill\" or \"more aggressive\", or name a style: \"turn it into drill\".");
    if (has (t, L"\\bjoke\\b"))
        return say ("Why did the kick break up with the bass? It needed some headroom. Now: a beat, a bass line or a melody?");
    if (has (t, L"^(does|do|is|are|was) (it|this|that|my|the)\\b.*\\b(good|ok(ay)?|right|bad|fine|too (loud|quiet|high|low|fast|slow|much|busy))$|\\b(can|do) you (hear|listen|see)\\b|\\bdo you (like|love|think)\\b|\\bwhat do you think\\b|\\bis (it|this|my \\w+) (any )?good\\b"))
        return say ("I can't hear, I only see the notes and settings, so that's for your ears to judge. If something bothers you, tell me what: \"the lead is too loud\", \"it's too busy\", \"the ending sounds weird\".");
    // --- small talk that is no command
    if (has (t, L"^(ok(ay)?|yes|yep|yeah|sure|alright|k|got it|no|nope|nah|lol|haha+|hm+|idk|good|great|nice|cool|perfect|awesome|sick|dope|fire|love it|(that|this|it)('s| is| sounds) (good|great|nice|cool|perfect|fire|dope|sick|better|awesome)|sounds (good|great)|not bad|i don'?t know|nothing|never ?mind)[!. ]*$"))
        return say ("Alright. Say \"help\" for everything I can do, or \"make me something\" for a loop to start from.");
    if (has (t, L"\\b(bored|you suck|you'?re (bad|stupid|dumb|useless)|(this|that) (sucks|is (bad|trash|ass|terrible))|i hate (this|it))\\b"))
        return say ("Fair enough. Try \"undo\" if I got something wrong, or \"surprise me\" and I'll write a new loop.");
    if (has (t, L"\\bwho (made|created|built|wrote) (you|this|beatbench)\\b"))
        return say ("Beatbench is a free, open source project. The About window in Settings has the details, and the Discord is where its community is.");
    if (has (t, L"\\blyrics?\\b"))
        return say ("Writing lyrics needs an AI provider: connect one in Settings, Assistant. I can give you something to sing over, though: say \"sad piano chords\".");
    // --- a word
    if (const auto m = match (t, L"^(?:what(?:'s| is| are| does| do)|whats|explain|define|describe|tell me about|meaning of|what do you mean by)\\s+(?:exactly\\s+)?(?:the (?:meaning|point|difference) of\\s+)?(.+?)(?:\\s+(?:mean|do|does|for|used for|in music))*[?. ]*$"); ! m.isEmpty())
        for (auto& [re, text] : glossary())
            if (has (m[1].trim(), (std::wstring (L"^(?:the )?(?:") + re + L")$").c_str()))
                return say (String (juce::CharPointer_UTF8 (text)));
    // --- advice
    if (has (t, L"^(why|is (my|the)|are (my|the)|what key|which key|what'?s a good|what is a good|what are (some )?good|good|how (do|can|to|should|would)|what makes|tips|any tips|advice|help)\\b|\\b(i'?m stuck|sounds? (bad|muddy|thin|empty|boring|weak|distorted|crunchy)|is (boring|repetitive|bland|empty)|writer'?s block|no ideas?)\\b") && (isQuestion (t) || t.startsWith ("tips") || t.startsWith ("any ") || t.startsWith ("advice") || t.startsWith ("help") || targetsIn (t, S).list.empty()))
        for (auto& [re, text] : advice())
            if (has (t, re) && ! has (t, L"\\b(record|import|export|save|open|metronome|undo|my (own )?samples?)\\b"))
                return say (String (juce::CharPointer_UTF8 (text)));
    return std::nullopt;
}

// numbers as words, so "eight bars" is "8 bars"
String digits (String t)
{
    static const std::vector<std::pair<const wchar_t*, const wchar_t*>> n { { L"\\btwo\\b", L"2" }, { L"\\bthree\\b", L"3" }, { L"\\bfour\\b", L"4" }, { L"\\bfive\\b", L"5" }, { L"\\bsix\\b", L"6" },
                                                                            { L"\\bseven\\b", L"7" }, { L"\\beight\\b", L"8" }, { L"\\bnine\\b", L"9" }, { L"\\bten\\b", L"10" }, { L"\\btwelve\\b", L"12" }, { L"\\bsixteen\\b", L"16" } };
    for (auto& [w, d] : n)
        t = replaced (t, w, d);
    return t;
}
} // namespace

// ---------------------------------------------------------------------------
// said on its own it asks for nothing: "ok good", "cool", "love it"
constexpr auto fillerRe = L"^((oh yeah|got it|ok(ay)?|good|great|nice|cool|perfect|awesome|sick|dope|amazing|fire|lit|love (it|that|this)|(that'?s|this is|it'?s|that is) (good|great|nice|cool|perfect|fire|dope|sick|better|awesome|it)|yes|yeah|yep|yup|alright|right|well|thanks|thank you|bro|bruh|dude|man|yo|hey|"
                          L"wow|oh|now|next|please|pls|one|job|much better|better|not bad|sounds? (good|great|nice|sick|fire|better)|i like (it|that|this)|really|so|very|a lot|too)[ ,.!]*)+$";

String cleaned (const String& question)
{
    auto t = question.replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x99")), "'").replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x9c")), "\"").replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x9d")), "\"");
    t = digits (replaced (t, L"\\s+", L" ").trim());
    {
        static const std::vector<std::pair<const wchar_t*, int>> nth { { L"(?:first|1st)", 1 }, { L"(?:second|2nd)", 2 }, { L"(?:third|3rd)", 3 }, { L"(?:fourth|4th)", 4 } };
        if (has (t, L"\\b(beats?|steps?)\\b"))
            for (auto& [a, x] : nth)
                for (auto& [b, y] : nth)
                    if (x != y)
                        t = replaced (t, (std::wstring (L"\\b(?:the )?") + a + L" (?:and|&) (?:the )?" + b + L" (beat|step)s?\\b").c_str(), (L"$1s " + std::to_wstring (x) + L" and " + std::to_wstring (y)).c_str());
    }
    // how people write in a chat (but names stay as they are typed)
    if (! has (t, L"\\b(rename|call|called|named?)\\b"))
    {
        static const std::vector<std::pair<const wchar_t*, const wchar_t*>> chat {
            { L"\\b(fuck(ing|in)?|fuckin'|fckin|freaking|frickin|damn|goddamn|bloody|tf|the (hell|fuck)( out of)?|asf|af|hella)\\b ?", L"" }, { L"\\bshit(ty|ter)?\\b", L"bad" },
            { L"\\bw/o\\b", L"without" }, { L"\\bw/ ?", L"with " }, { L"\\bwanna\\b", L"want to" }, { L"\\bgonna\\b", L"going to" }, { L"\\bgimme\\b", L"give me" }, { L"\\b(lemme|let me) (get|have|hear)\\b", L"give me" },
            { L"\\bhit me with\\b", L"give me" }, { L"\\bmelo(s)?\\b", L"melody" }, { L"\\bvol\\b", L"volume" }, { L"\\bverb\\b", L"reverb" }, { L"\\b(u|ya)\\b", L"you" }, { L"\\bur\\b", L"your" }, { L"\\bthx\\b", L"thanks" },
            { L"\\b(sumn|smth|sth|somethin|some thing)\\b", L"something" }, { L"\\b(diff)\\b", L"different" }, { L"\\b(lil|lil'|lill|litle)\\b", L"little" }, { L"\\b(rly|rlly)\\b", L"really" }, { L"\\bidk\\b,? ?(?=\\S)", L"" }, { L"\\bbasslines?\\b", L"bass line" },
            { L"\\b([a-g]) sharp\\b(?= (minor|major|min|maj)|$)", L"$1#" }, { L"\\b([a-g]) flat\\b(?= (minor|major|min|maj)|$)", L"$1b" }, { L"^(put|make|move|change|get) (it|this|everything|the (?:song|beat|track)) (?:in|to|into) ([a-g][#b]?)$", L"change the key to $3" },
            { L"^(drop|reduce|decrease|cut|bring down|take down) the (tempo|bpm|speed) by", L"lower the tempo by" }, { L"\\b(an?|some|another) ((?:\\w+ )?)solo\\b", L"$1 $2melody" },
            { L"^(write|play|make|compose|create|give) (?:me )?something ((?:\\w+ )*?)(?:on|with|for) (?:the |an? )?(\\w+)$", L"write a $2melody on $3" },
            { L"^(?:the |my )?(?!speed|slow|turn|calm|tone|volume|more|less|hurry|shut|lock|break|build|back|go|cheer|mix|switch|it|that|this|pitch|octaves?|tempo|way|bit|move|spice|shift|change|bring|take|sit|come|one|step|steps|an|a)(\\w+(?: hats?)?) (up|down)( a (?:bit|little|lot|touch))?$", L"turn the $1 $2$3" },
            { L"^(everything|it|this|it all|the mix|my mix) (sounds?|is|feels?) (so |really |too |a bit |kinda |very )*(messy|rough|unbalanced|amateur|cheap)$", L"mix it for me" }, { L"^make (it|this) (sound )?(more )?(expensive|clean|crisp|big and clean)$", L"mix it for me" }, { L"^make (it|this) (more )?(danceable|dancey|dance|bang|slap|knock)$", L"make it more energetic" },
            { L"^(explain|tell me|describe|do you know) what (?:an? |the )?(.+?) (is|are|means|does)$", L"what is $2" }, { L"\\bi want it to (feel|sound|be) ", L"make it " },
            { L"\\bsaw ?(wave|tooth)( wave)?\\b", L"supersaw" },
            { L"^make (the |my )?(\\w+(?: hats?)?) (?:really )?pop( more| out)?$", L"make the $2 punchier" },
            { L"^(slow|speed|bring|take|drop|bump) (it|this|the (?:beat|song|tempo|track)) (?:up |down )?to (\\d{2,3})( bpm)?$", L"tempo $3" },
            { L"\\b(the )?and of (?:beat )?1\\b", L"step 3" }, { L"\\b(the )?and of (?:beat )?2\\b", L"step 7" }, { L"\\b(the )?and of (?:beat )?3\\b", L"step 11" }, { L"\\b(the )?and of (?:beat )?4\\b", L"step 15" },
            { L"^(the |my )?(drums?|beat|hats|bass|melody|lead|chords)( pattern| part)? (feels?|sounds?|is|are) (too |a bit |so |kinda |really )*(empty|sparse|bare|thin on notes)$", L"more notes in the $2" },
            { L"^(?:i )?(?:need|want|add|give me) (?:something|a sound|an instrument) (?:for|in) the back(?:ground)?$", L"what should i add next" },
            { L"^make (?:the |my )?(.+?) (?:play )?(?:in )?(16th|8th|quarter|4th|sixteenth|eighth)s?(?: notes?)?$", L"make the $1 play every $2 note" },
            { L"^make (?:the |my )?(kick|bass) and (?:the )?(kick|bass) (?:hit|play|line up|land)(?: together| at the same time| at once)?$", L"make the bass follow the kick" },
            { L"^make (?:the |my )?(song|track|beat) end (properly|nicely|better|well|right)$|^(?:write|make|add) (?:me )?(?:a |an )?(?:proper |real |good |nice )?(ending|outro)$", L"add an outro" },
            { L"\\bmake the (piano|guitar|flute|violin|strings) part\\b", L"make the melody" }, { L"\\bfinger ?snaps?\\b", L"snap" },
            { L"^(change|swap|switch|turn|make) (the \\w+(?: hats?)?) (to|into|for) something like (an? )", L"$1 $2 $3 $4" }, { L"^(can|could) you (?=explain|describe|tell me)", L"" }, { L"^explain what (?:an? |the )?(.+?) (is|are|means|does)$", L"what is $1" },
            { L"^clean( up)? (the |my )?(low ?end|lows|bass frequencies|mud|muddiness|mix|frequencies)( up)?$", L"mix it for me" },
            { L"^(tighten|line|clean)( up)? (the |my )?(drums|beat|timing|groove|hits)( up)?$", L"quantize the drums" },
            { L"^(?:can (?:we|i|you) |could (?:we|i|you) )?(?:let'?s try|try|what if|what about|how about|see how|hear)(?: we (?:make|made|put|had|play|played|try|tried|use|used)| you (?:make|made))? (?:the |my )?(\\w+(?: hats?)?) (?:on|as|with|was|were|is|played by|playing) (?:the |an? |some )?((?!\\d|more|less|not|beats?|steps?|the|louder|quieter|softer|lower|higher|every)[a-z][\\w ]*)$", L"play the $1 on a $2" }, { L"^(?:let'?s |i want to |can (?:i|we) )?(?:hear|try|play|have) it (?:with|on|as) (?:an? |some )?((?!\\d|more|less|the )[a-z][\\w ]*)$", L"play the melody on a $1" },
            { L"^i (?:like|love|liked) (?:the|this|that|my) (\\w+),? but (?:the |its |it's )?(rhythm|timing|notes?|tune|ending|end)( is| are|'s|s)? .*", L"change the $2 of the $1" },
            { L"^(the|my) (\\w+(?: hats?)?) (?:is|are) (?:way |a bit |far |much )?too (long|short)$", L"make the $2 $3-er" }, { L"\\blong-er\\b", L"shorter" }, { L"\\bshort-er\\b", L"longer" },
            { L"^(the|my) (\\w+(?: hats?)?) (?:sounds?|is|are|feels?) (?:so |really |too |a bit |kinda |very |way )*(cheap|fake|cheesy|lame|ugly|horrible|awful|terrible|amateur|weird)$", L"change the $2's sound" },
            { L"\\b(piercing|ear.?splitting|hurts my ears|hurting my ears|ice.?pick)\\b", L"harsh" },
            { L"^(the|that|my) (old|previous|last|first|original|other) (one|version|\\w+) (was|sounded|is|sounds) (much |way |a lot )?better$", L"undo" },
            { L"^(turn|bring|set|put|pull) (?:the |my )?(\\w+(?: hats?)?) (?:up |down )?(?:to|at) (\\d{1,3})$", L"set the volume of the $2 to $3%" },
            { L"^(loop|repeat|play) (?:only |just )?(?:the )?first (\\d+) bars$", L"loop bars 1 to $2" }, { L"^(add|make|create|put) (?:me )?(?:a |an |the )?(?:second|third|2nd|3rd|2|3) (drop|verse|chorus|breakdown|break|bridge|build.?up)$", L"add a $2" },
            { L"^(\\d{2,3})$", L"tempo $1" }, { L"^make it (really |very |super )?slow$", L"slower" }, { L"^make it (really |very |super )?fast$", L"faster" }, { L"^(change|switch|set|turn) (the )?(genre|style|vibe|mood|feel|feeling)( of (it|this|the \\w+))? (to|into) (an? )?(something )?", L"make it " },
            { L"^put (it|this|that|them|everything) (all )?together( into a song)?$", L"arrange it into a song" }, { L"^(\\w+(?: hats?)?) (?:hard |more |a bit )?(left|right)$", L"pan $1 $2" }, { L"^(\\w+) \\+ ?\\d+( ?db)?$", L"$1 louder" }, { L"^(\\w+) - ?\\d+( ?db)?$", L"$1 quieter" },
            { L"^(which|what) notes (sound good|fit|work|go|are good).*", L"what key is this in" }, { L"^(it |this |the (song|beat) )?(needs|is missing|'?s missing|could use|lacks)( some| a bit of| a little)? (something|more|spice)( else| more| extra)?$|^(it|this|that)'s missing something$|^add (something|more|stuff|more stuff|more instruments|more sounds|more things|anything)( (cool|nice|else|to (it|this|the \\w+)))?$|^add to (it|this)$", L"what should i add next" },
            { L"^(it |this |the (song|beat|track) )?(needs|wants|could use) (more |some )?(energy|hype|power)$", L"make it more energetic" }, { L"^add (some |more |a bit of )?perc(ussion|s)?$", L"put a shaker on the offbeats" },
            { L"^(delete|remove|erase|get rid of|wipe) (all |all of )?(the |its )?(notes|steps|hits) (in|on|of|from) (the|my) ", L"clear the " }, { L"^(delete|remove|erase|get rid of|wipe) (all |all of )?(the |my )(?!last|first|few|other|same|wrong|bad|extra|high|low)(\\w+(?: hat)?) (notes|steps|hits)$", L"clear the $4" },
            { L"^(swap|switch|exchange|trade) (?:the |my )?(\\w+(?: hats?)?) (?:and|&) (?:the |my )?(\\w+(?: hats?)?)( sounds?| patterns?| steps| hits)?$", L"swap $2 with $3$4" },
            { L"^(?:way |far )?too many (notes|hits)$", L"fewer $1 in it" }, { L"^(more|fewer|less) (notes|hits)$", L"$1 $2 in it" }, { L"^(master|finish mixing|polish) (the |my |this )?(song|track|mix|beat|it)\\b|^(balance|fix) (the |my )?(levels|mix|volumes)$|^make (it|this|the (song|beat|mix|track)) (sound )?(more |ready for |all )?(professional|polished|tiktok|radio|radio.?ready|release|studio.?quality|spotify|youtube)\\b.*", L"mix it for me" },
            { L"\\b(the |my )?kick (and|&) (the |my )?(bass|808)( are| is| to| do| both)?( not)? (clash|fight|compet|overlap|mush)\\w*.*|\\b(the |my )?(bass|808) (and|&) (the |my )?kick( are| is| to| do| both)?( not)? (clash|fight|compet|overlap|mush)\\w*.*", L"sidechain the bass to the kick" }, { L"^(make|stop) sidechain", L"sidechain" },
            { L"^(end|finish|close) (the song|it|the track|this) with (just |only )?", L"add an outro with just " }, { L"^(start|open|begin) (the song |it |the track |this )?with (just |only )", L"add an intro with just " },
            { L"^(halve|half) the (tempo|speed|bpm)$", L"make it half time" }, { L"\\ba whole (step|tone)\\b", L"2 semitones" }, { L"\\ba half (step|tone)\\b", L"1 semitone" }, { L"^(transpose|pitch|tune|move) (the (whole )?(song|track|beat)|it all) ", L"$1 everything " },
            { L"^(put|move|transpose|change|get|make|play) (everything|it|this|it all|the (?:whole )?(?:song|track|beat)|all of it) (?:in|into|to|in the key of) ([a-gA-G](?:#|b)? ?(?:minor|major|min|maj|dorian|phrygian|lydian|mixolydian))$", L"change the key to $3" },
            { L"^what does (the |a |an )?(\\w+)( knob| button| slider| control)? do$", L"what is $2" }, { L"\\bcompress(ion on|or on)? (the|my)\\b", L"punchier $2" }, { L"^add (some |more |a few )*(notes|hits) (between|in between|to|in|on) (the|my)\\b", L"more $2 in the" },
            { L"^(make|let|have) (the |my )?(.+?) (play|hit|go|be) (on )?(every|each) ", L"$3 on every " }, { L"^(write|make|create|give me|add) (an? |some )?(\\w+ )?bass ?lines? (that |which |to )(follows?|match(es)?|locks? (in )?(with|to)|goes with|hits? with|plays? with) (the \\w+)", L"make the bass follow $9" },
            { L"\\b(melody|lead|bass ?line|hook|riff|tune)( \\w+)? (over|on top of|for|to go with|that fits|that goes with|to fit|under|to match) (the|my|this|these) (chords?|beat|drums|bass ?line|bass|melody|song|track|progression|pattern)\\b", L"$1$2" }, { L"\\b(melody|lead|bass ?line|hook|riff|tune|chords) that (fits?|works|matches|goes with it)$", L"$1" },
            { L"\\b(kill|cut|lose|turn off|disable|drop|no more|get rid of|remove) (the |all (the )?)?(reverb|delay|echo|distortion|drive|width|swing|glide)\\b", L"take off the $4" },
            { L"^(turn|switch|shut) off (the|my) (?!metronome|reverb|delay|echo|swing|scale|loop|side|glide|snap|click|drive|auto|limiter|clipper)", L"mute $2 " }, { L"^(turn|switch|shut) (the|my) (?!metronome|reverb|delay|echo|swing|scale|loop|side|glide|snap|click|drive|auto|limiter|clipper)(\\w+( \\w+)?) off\\b", L"mute $2 $3" },
            { L"^bring back (the|my)\\b|^bring (the|my) (?=\\w+( \\w+)? back in?$)", L"unmute the" }, { L"^(unmute the .*) back( in)?$", L"$1" },
            { L"\\b(?:i )?(?:want|need|would like) ((?:the|my|it|this|that)\\b(?:(?! and | to ).)*) to (?:be |sound |feel |have |get )?(?=\\w)", L"make $1 " }, { L"\\band ((?:the|my) \\w+(?: \\w+)?) to (?:be|sound|feel|get) ", L"and make $1 " }, { L"\\b((?:the|my) \\w+(?: \\w+)?|it|this|that) (?:should|needs to|has to|could|must|gotta|has gotta|ought to) (?:be|sound|feel|get) ", L"make $1 " },
            { L"^(make .*?) (?:sound|feel|be) (?!like\\b)(?=\\w)", L"$1 " }, { L"^make (.+?) (?:an?|1|one) octave (higher|up)$", L"move $1 up an octave" }, { L"^make (.+?) (?:an?|1|one) octave (lower|down|deeper)$", L"move $1 down an octave" },
            { L",?( but)? not too (much|many|loud|hard|crazy|heavy)$", L" a little" }, { L"^(?:i want |i need |needs? |it needs |add |a little |a bit |some )*(more|less) bass$", L"$1 bass" },
            { L"\\bcan (we|i) (get|have|hear)\\b|\\bcould (we|i) (get|have|hear)\\b|\\bi'?d love\\b", L"give me" }, { L"^(how|what) (about|bout|abt) (adding |putting |using )?(?=an? |some )", L"add " }, { L"^(how|what) (about|bout|abt) (?=\\w+ing )", L"" }, { L"^what if (we|you|it|i)( were to| had)? ", L"" },
            { L"\\bthere(?:'?s| is) (?:way |far |just )?too much\\b", L"less" }, { L"\\bthere(?:'?s| is| are) (?:way |far |just )?too many\\b", L"fewer" }, { L"\\bthere(?:'?s| is) not enough\\b|\\bthere isn'?t enough\\b", L"more" },
            { L"^(ditch|scrap|yeet|axe|nuke|toss|dump|bin|trash|nix)\\b", L"remove" }, { L"^(slap|toss|chuck|stick|drop|throw|pop|sprinkle|whack|sneak) (in|on|down) ?(?=an? |some |another )", L"add " }, { L"^(slap|chuck|stick|throw|pop|sprinkle|toss) (?=an? |some |another )", L"add " },
            { L"\\bswap out\\b", L"swap" }, { L"\\btake (\\S+ ?\\S*) (off|out) (of )?(the )?(beat|song|mix|project)\\b", L"remove $1" }, { L"\\badding (?=an? |some )", L"add " }, { L"\\bmaking (?=it|the|this)", L"make " }, { L"\\bteh\\b", L"the" }, { L"\\bsoudn", L"sound" },
        };
        for (auto& [from, to] : chat)
            t = replaced (t, from, to);
        t = t.trim();
    }
    // politeness and run-ups say nothing about what is wanted ("hi hat" isn't a greeting)
    for (int i = 0; i < 10; ++i)
    {
        const auto was = t;
        t = replaced (t, L"^(?:hey|hi(?=[ ,]+(?!hats?\\b))|hello(?= ?,)|yo|ok(?:ay)?|alright|so|um+|uh+|well|please|pls|plz|now|next|also|and|then|but|just|beatbench|(?:can|could|would|will|can't|couldn't) (?:you|u|we|ya)(?: please| maybe| just)?|"
                         L"i(?:'d| would) (?:like|love)(?: (?:you|it if you))?(?: to)?|i (?:want|need|wish) (?:you )?(?:to|would)|i wanna|i'm trying to|i think you should|you should|we should|we need to|you need to|help me(?: to)?(?= \\w)|let'?s|lets|go ahead and|try (?:to|and)|maybe|actually|quickly|"
                         L"do me a favou?r and|feel free to|would you mind|is it possible to|i was wondering if you could|for (?:me|now))\\b[ ,]*(?=\\S)", L"").trim();
        // "ok good, now add a lead": a word of praise before the request
        t = replaced (t, L"^(?:good|great|nice|cool|perfect|awesome|sick|dope|amazing|fire|lit|love (?:it|that|this)|(?:that'?s|this is|it'?s|that is|sounds?) (?:really |so |pretty )?(?:good|great|nice|cool|perfect|fire|dope|sick|better|awesome|it)|yes|yeah|yep|yup|yea|right|thanks|thank you|hm+|nah|no|nope|bro|bruh|"
                         L"dude|man|fam|fr|ngl|tbh|lol|lmao|wow|oh|ah|wait|got it|sounds good|not bad|much better|good job|well done|i like (?:it|that|this))(?:[,.!;:]+\\s*|\\s+(?=(?:now|but|so|and|then|can|could|please|let'?s|next|add|make|change|turn|put|give|mute|try|also|the|bro|good|great|nice|thanks|job|man|just)\\b))(?=\\S)", L"").trim();
        t = replaced (t, L"[ ,]*\\b(?:please|pls|plz|thanks|thank you|thx|for me|right now|if (?:you|u) can|if possible|bro|bruh|man|dude|fam|fr|tho|though|rn|asap|ngl|tbh|lol|lmao|haha|no cap|on god|real quick|for now|will you|would you|can you|ok|okay|and stuff|or something|or whatever)[ .!?]*$", L"").trim();
        if (t == was || t.isEmpty())
            break;
    }
    return t.isEmpty() ? question.trim() : t.trimCharactersAtEnd (" .!?");
}

bool isQuestion (const String& text)
{
    return has (text.trim(), L"^(where|how|what|whats|which|why|when|who|show me|is|are|am|can i|do i|do you|does|did|explain|define|describe|tell me|teach me|have you|should i|list)\\b");
}

std::optional<LocalReply> answerFor (const String& text, const juce::var& project) { return answer (text.toLowerCase(), project); }

juce::StringArray explanations (const String& text)
{
    std::vector<std::pair<int, String>> at;
    const std::wstring w (text.toWideCharPointer());
    for (auto& [re, say] : glossary())
    {
        std::wsmatch m;
        if (std::regex_search (w, m, std::wregex (L"\\b(?:" + std::wstring (re) + L")\\b")))
            at.emplace_back (static_cast<int> (m.position (0)), String::fromUTF8 (say));
    }
    std::stable_sort (at.begin(), at.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    juce::StringArray out;
    for (auto& a : at)
        out.add (a.second);
    return out;
}

std::optional<LocalReply> commandFor (const String& question, const juce::var& project, Told told)
{
    auto text = question;
    // "everything but the drums" is one thing; "I don't like the lead, change it" asks once
    text = replaced (text, L"\\b(everything|everyone|every channel|all( of (it|them))?|anything) (but|except|besides|apart from|other than|minus)( for)?\\b", L"everything except");
    text = replaced (text, L"^take (this|the|my) (current |open )?(pattern|beat|loop),? and\\b", L"");
    text = replaced (text, L"\\b(don'?t like|hate|trash|garbage|sucks?|bad|boring|awful|terrible|annoying|weird|off|wrong|ass|mid|lame)\\b(\\s*[,.;]|\\s+(so|and))*\\s*((please|can you|could you|just)\\s+)*(change|fix|switch|replace|redo|swap) (it|them|that|this)\\b( up| out)?", L"$1, change");
    text = replaced (text, L"\\b(don'?t like|hate|trash|garbage|sucks?|bad|boring|awful|terrible|annoying|weird|off|wrong|ass|mid|lame), change$", L"$1");
    // the bass is what is too loud there, not everything
    text = replaced (text, L"\\b(drown(?:s|ing)?|cover(?:s|ing)?|overpower(?:s|ing)?|overwhelm(?:s|ing)?|dominat(?:es|ing)|mask(?:s|ing)?)( out| up)?( everything| all| the rest| the (other|whole)| the \\w+| other)( \\w+)?( out| up| else)*$", L"too loud");
    // "play the chords on a rhodes": the instrument it plays
    text = replaced (text, L"^(?:put|play|move|do|have|switch|let) (?:the |my )(lead|melody|chords|chord|pads?|bass|bass ?line|arp|riff|notes|tune)(?: play(?:ed)?)? (?:on|with|using|by|over to) (an? (?!loop|track|new|pattern|copy|bar|beat))", L"change the $1 to $2");
    if (has (text, L"\\bsong\\b")) // (a song has those)
        text = replaced (text, L",? (?:with|that has|including|containing) (?:(?:an?|the|some|its|all|\\d+) )?(?:intros?|verses?|chorus(?:es)?|hooks?|bridges?|drops?|outros?|break ?downs?|build.?ups?|sections)(?:[ ,]*(?:and|an?|the|then|\\d+|intros?|verses?|chorus(?:es)?|hooks?|bridges?|drops?|outros?|break ?downs?|build.?ups?|everything|sections)\\b)*", L"");
    // "less hats more kick", "kick up snare down"
    text = replaced (text, L"^((?:more|less|fewer) \\w+(?: hats?)?) (?=(?:more|less|fewer) \\w+(?: hats?)?$)", L"$1, ");
    text = replaced (text, L"^(\\w+) (up|down)[ ,]+(?:and )?(\\w+) (up|down)$", L"turn the $1 $2, turn the $3 $4");
    // "no open hats", "i don't want the clap": it goes quiet, nothing is deleted
    if (const auto m = match (text, L"^(?:i )?(?:don'?t want|do not want|don'?t need|no|without) (?:the |any |an? )?(\\w+(?: hats?)?)(?: (?:any ?more|in it|in this|please))?$"); ! m.isEmpty() && targetsIn (m[1], project).any() && besidesNames (m[1], project).isEmpty())
        text = "mute the " + m[1];
    // "make the second half louder": one stretch of the song has no volume of its own, so say how instead of turning it all
    if (has (text, L"\\b(half|bars?|verse|chorus|intro|outro|bridge|drop|break ?down|ending)\\b") && has (text, L"\\b(louder|quieter|softer)\\b") && ! targetsIn (text, project).any())
        return LocalReply { "I can't turn up just one stretch of the song in one go. For a rise, say \"fade in the drums\"; for one part, name it (\"make the lead louder\"). To draw the volume yourself, add an automation lane for the master in the playlist (F5).", {} };
    // the parts of a message: "add a flute and make it quieter, then mute the hats" ("2 and 4" stays together)
    juce::StringArray parts;
    {
        auto t = replaced (text, L"\\s*(?:;|[.!?](?=\\s)|,?\\s*\\b(?:and then|after that|then|and also|also|plus|but|while you'?re at it|as well as|followed by)\\b)\\s*", L"\n");
        t = replaced (t, L"\\s*(?:,|&|\\band\\b)(?!\\s*(?:and\\s+)?(?:\\d+\\b(?! (?:(?:more|new|different|other|good|nice) )*(?:kicks|snares|claps|rims|snaps|hats|hi.?hats|open hats|closed hats|toms|cymbals|crashes|shakers|percs?|percussions?|808s|bass(?:es)?|leads|synths|plucks|guitars|pianos|keys|pads|bells|strings|violins|flutes|horns|vocals|sounds)\\b)|(?:no|without|with no)\\b))\\s*(?:and\\s+)?", L"\n");
        parts = juce::StringArray::fromLines (t);
        parts.trim();
        parts.removeEmptyStrings();
    }
    // only names, no verb: "the kick", "snare", "my bass"
    const auto bare = [&] (const String& p)
    {
        const auto t = targetsIn (p, project);
        return (t.any() || t.missing.isNotEmpty()) && besidesNames (p, project).isEmpty();
    };
    static constexpr auto addRe = L"^(?:add|insert|include|bring in|put in|throw in|load|get me|give me|i need|i want|need|want|get)\\b";
    for (int i = 1; i < parts.size();) // "mute the kick and the snare": one command for both
        if (bare (cleaned (parts[i])) && has (cleaned (parts[i - 1]), L"^(mute|unmute|solo|unsolo|only|just|isolate|pan|clear|delete|remove|get rid of|turn|make|lower|raise|boost|silence|bring|cut|keep|only|leave)\\b") && targetsIn (parts[i - 1], project).any()
            && ! has (parts[i - 1], L"\\b(an?|some|beat|song|chords|bass ?line|melody)\\b") && ! words::stepsIn (parts[i - 1].toLowerCase()))
        {
            parts.set (i - 1, parts[i - 1] + " and " + cleaned (parts[i]));
            parts.remove (i);
        }
        else
            ++i;

    if (told.whole)
        parts = juce::StringArray (text);
    // tried out on a copy as it goes, so each part sees what the ones before it did
    model::ProjectState copy;
    copy.setProject (js::deepCopy (project));
    const auto& S = copy.project();
    Context cx { S, {} };
    cx.earlier = told.about;
    cx.instead = told.instead;
    if (told.group != nullptr)
        cx.group = *told.group;
    LocalReply out;
    juce::StringArray said, lost;
    String before, lastCommand;
    int understood = 0;
    const auto take = [&] (const juce::Array<juce::var>& acts, const juce::StringArray& say, const String& command)
    {
        const auto wasLast = cx.last;
        Hooks none;
        const auto did = assistant::run (copy, acts, none);
        for (auto& [i, id] : did.made) // the same ids when it is done for real
            js::set (acts[i], "as", id);
        out.actions.addArray (acts);
        said.addArray (say);
        lastCommand = command;
        ++understood;
        std::vector<String> added;
        for (auto& [i, id] : did.made)
            if (js::get (acts[i], "do").toString() == "addChannel")
                added.push_back (id);
        if (! added.empty())
        {
            if (told.fresh == nullptr || std::exchange (*told.fresh, false))
                cx.group.clear();
            cx.group.insert (cx.group.end(), added.begin(), added.end());
            if (told.group != nullptr)
                *told.group = cx.group;
        }
        if (added.size() > 1 && cx.last == wasLast)
            cx.last = added;
        // "it" is what was just added or written
        if (cx.last == wasLast || cx.last.empty())
            for (auto& a : acts)
                if (const auto what = js::get (a, "do").toString(); what == "addChannel" || what == "notes" || what == "sampler")
                    cx.last = { js::get (S, "sel").toString() };
    };
    const auto command = [&] (const String& raw)
    {
        const auto t = raw.toLowerCase();
        if (told.whole)
        {
            const auto m = told.make (raw, S);
            if (m)
                take (m->actions, { m->say }, raw);
            return m.has_value();
        }
        {
            Reply r;
            if (severalCommand (t, cx, r, told.writer))
            {
                take (r.acts, r.say, raw);
                return true;
            }
        }
        {
            Reply r;
            if (songCommand (t, cx, r, told.writer) || editCommand (t, raw, cx, r, told.writer))
            {
                take (r.acts, r.say, raw);
                return true;
            }
        }
        Reply r;
        const bool writing = has (raw, L"^(make|write|create|generate|give|compose|cook|build)\\b"), hearing = has (raw, L"^((un)?solo|(un)?mute|only|isolate|silence|just (the|play))\\b");
        const bool steps = ! writing && stepsCommand (t, cx, r); // "put a snare on beat 3" isn't a beat to write
        if (! steps && ! cx.instead && ! hearing)
            if (const auto m = told.make (raw, S)) // (it writes something)
            {
                cx.last.clear();
                take (m->actions, { m->say }, raw);
                return true;
            }
        if (steps || projectCommand (t, raw, cx, r) || structureCommand (t, raw, cx, r, told.writer.rnd) || mixCommand (t, cx, r))
        {
            take (r.acts, r.say, raw);
            return true;
        }
        return false;
    };
    for (auto part : parts)
    {
        part = told.whole ? part : cleaned (part);
        if (has (part, fillerRe) && ! told.whole)
            continue;
        if (understood > 0 && has (part, L"^(keep|leave) (the|my|it|everything|all)\\b")) // (nothing touched it)
            continue;
        // "add some reverb", in a talk about the flute
        if (cx.last.empty() && cx.earlier.size() == 1 && ! cx.instead && has (part.toLowerCase(), L"^(add|give it|needs?|more|less|some|put|maybe|with|remove|no|take off)\\b.*\\b(reverb|delay|echo|distortion|drive|width|saturation|glide|highs|lows|mids|treble|low end)$") && ! targetsIn (replaced (part, L"\\blow end\\b", L" "), S).any() && ! has (part, itRe))
            part << " on it";
        // "I don't like the lead. Change it": the complaint did
        if (understood > 0 && has (part, L"^((change|fix|switch|replace|redo|swap|improve|do something about|spice|mix|liven|vary|shake) (it|them|that|this)( up| out)?( a (bit|little))?|change( up| out)?( a (bit|little))?|make (it|them) (better|different|more (interesting|exciting|fun)|less (boring|repetitive)))$") && has (lastCommand, L"\\b(don'?t like|hate|trash|garbage|sucks?|bad|boring|repetitive|dull|awful|terrible|annoying|weird|off|wrong|ass|mid|lame|too \\w+)\\b"))
            continue;
        if (bare (part) && ! cx.instead)
        {
            if (lastCommand.isEmpty())
            {
                before << (before.isEmpty() ? "" : " and ") << part; // "the kick and the snare are too loud"
                continue;
            }
            if (has (lastCommand, addRe) && command ("add " + part)) // "add a kick, snare and hats"
                continue;
            cx.instead = targetsIn (part, S); // the same again
            const bool ok = ! cx.instead->list.empty() && command (lastCommand);
            cx.instead.reset();
            if (ok)
                continue;
        }
        auto whole = before.isEmpty() ? part : before + " and " + part;
        before.clear();
        // "make it slower and darker": the second is about the same thing
        if (has (lastCommand, L"^make\\b") && has (whole, L"^((a (little |tiny )?bit|a little|much|way|more|less|slightly|even|very|really) )*\\w+$") && targetsIn (whole, S).list.empty() && ! has (whole, L"^(play|stop|undo|redo|more|less|again|loop|save|export|faster|slower)$"))
            whole = "make it " + whole;
        if (command (whole))
            continue;
        // what the verb of the last part leaves out: "add a verse and a chorus", "make the kick louder and shorter"
        if (const auto verb = match (lastCommand, L"^(add|insert|put|give me|write|remove|delete|clear|mute|solo|turn (?:up|down)|make|pan|set|tune|pitch|move|change|give|turn|swap|raise|lower)\\b"); ! verb.isEmpty() && ! has (whole, L"^(make|add|turn|put|set|remove|delete|write|give|change|play|stop)\\b"))
        {
            if (verb[1] == "make" ? ! cx.last.empty() && command ("make it " + whole) : command (verb[1] + " " + whole))
                continue;
        }
        lost.add (whole);
    }
    if (before.isNotEmpty())
        lost.add (before);
    if (understood == 0 || (! lost.isEmpty() && parts.size() > 1 && understood < lost.size()))
        return std::nullopt;
    told.about = cx.last;
    // (one window at the end is enough)
    for (int i = out.actions.size() - 1, seen = 0; i >= 0; --i)
        if (js::get (out.actions[i], "do").toString() == "open" && seen++ > 0)
            out.actions.remove (i);
    out.say = said.joinIntoString (" ");
    if (! lost.isEmpty())
        out.say << " I didn't get this part: \"" << lost.joinIntoString ("\", \"") << "\".";
    return out;
}

std::optional<LocalReply> suggestionsFor (const String& text, const juce::var& project)
{
    const auto tg = targetsIn (text, project);
    if (tg.list.empty() || tg.all || isQuestion (text))
        return std::nullopt;
    const auto& c = tg.list.front();
    const auto n = "the " + (tg.drums ? String ("drums") : nameOf (c).toLowerCase());
    const bool drum = tg.drums || drumCats().contains (catOf (c));
    juce::StringArray say { "make " + n + " louder", "change " + n, "more reverb on " + n };
    if (tg.drums)
        say.addArray ({ "make the drums busier", "add a drum fill" });
    else if (drum)
        say.addArray ({ n.substring (4) + " on every beat", "add a roll at the end of " + n, "pick a different " + n.substring (4) });
    else
        say.addArray ({ "change the ending of " + n, "make " + n + " simpler", "move " + n + " up an octave", "change the sound of " + n });
    return LocalReply { "I see it's about " + n + ", but not what to do with it. You could say:\n- " + say.joinIntoString ("\n- ") + "\n\nSay \"help\" for everything I can do.", {} };
}

// ---------------------------------------------------------------------------
static const std::set<String>& musicWords()
{
    static const std::set<String> known = []
    {
        std::set<String> k;
        for (auto* words : { "add make write create give play stop pause start mute unmute solo unsolo louder quieter softer volume reverb delay echo distortion drive stereo width wider narrower pan left right "
                             "center middle tempo faster slower speed swing key scale major minor dorian phrygian mixolydian pentatonic harmonic pattern patterns playlist mixer piano roll channel rack sampler "
                             "vocal vocals studio sidechain browser export metronome undo redo clear delete remove rename swap replace change beat beats drums groove chords chord progression bass bassline melody "
                             "lead synth arpeggio hook riff song loop trap house techno drill phonk lofi reggaeton afrobeats jungle garage dubstep disco funk rock synthwave amapiano hyperpop ambient "
                             "happy dark dreamy emotional uplifting jazzy energetic aggressive kick snare clap hihat hats cymbal crash percussion shaker tambourine cowbell guitar violin cello trumpet trombone "
                             "saxophone flute clarinet organ strings brass marimba kalimba ukulele banjo harp choir octave semitone transpose brighter darker punchier offbeat offbeats every another "
                             "reverse reversed ending beginning different simpler busier longer shorter higher lower variation interesting harmony humanize arrange intro outro verse chorus bridge breakdown buildup battle fill ghost notes sadder darker happier softer harder punchy boring repetitive "
                             "snares claps kicks shakers basses leads pads bells pianos guitars instrument sound sounds sample record recording settings automation velocity quantize equalizer compressor compression saturation arrangement bars tutorial" })
            for (auto& w : juce::StringArray::fromTokens (words, " ", ""))
                k.insert (w);
        return k;
    }();
    return known;
}
static const std::set<String>& plainWords()
{
    // words that are right as they are (never "corrected" into music)
    static const std::set<String> common = []
    {
        std::set<String> k;
        for (auto& w : juce::StringArray::fromTokens ("about after again also been being best both could does done down each even ever find from getting give good have hear help here into just keep kind know like little "
                                                      "long look made many more most much must need next nice only open other over please pretty really same should show some something still sure take than that them then "
                                                      "there these they thing things think this those through time turn under until very want well were what when where which while will with without work would your "
                                                      "boom place bring drop change party store phone money friend water world people great small large black white green where's could've computer", " ", ""))
            k.insert (w);
        return k;
    }();
    return common;
}
bool ordinary (const String& text)
{
    const auto w = juce::StringArray::fromTokens (text.toLowerCase(), " -", "");
    return std::all_of (w.begin(), w.end(), [] (auto& x) { return x.isEmpty() || musicWords().count (x) > 0 || plainWords().count (x) > 0; });
}
String respelled (const String& text, const juce::var& project)
{
    const auto &known = musicWords(), &common = plainWords();
    std::set<String> names;
    if (const auto* chans = js::get (project, "channels").getArray())
        for (auto& c : *chans)
            for (auto& w : juce::StringArray::fromTokens (plain (nameOf (c)), " ", ""))
                if (w.length() > 3)
                    names.insert (w);
    const auto distance = [] (const String& a, const String& b)
    {
        // edits to turn a into b; two letters swapped count as one
        const int n = a.length(), m = b.length();
        std::vector<std::vector<int>> d (static_cast<size_t> (n + 1), std::vector<int> (static_cast<size_t> (m + 1)));
        for (int i = 0; i <= n; ++i)
            for (int j = 0; j <= m; ++j)
            {
                auto& x = d[static_cast<size_t> (i)][static_cast<size_t> (j)];
                if (i == 0 || j == 0)
                {
                    x = i + j;
                    continue;
                }
                x = std::min ({ d[static_cast<size_t> (i - 1)][static_cast<size_t> (j)] + 1, d[static_cast<size_t> (i)][static_cast<size_t> (j - 1)] + 1,
                                d[static_cast<size_t> (i - 1)][static_cast<size_t> (j - 1)] + (a[i - 1] == b[j - 1] ? 0 : 1) });
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                    x = std::min (x, d[static_cast<size_t> (i - 2)][static_cast<size_t> (j - 2)] + 1);
            }
        return d[static_cast<size_t> (n)][static_cast<size_t> (m)];
    };
    auto words = juce::StringArray::fromTokens (text, " ", "");
    for (auto& w : words)
    {
        const auto bareWord = w.toLowerCase().trimCharactersAtEnd (",.!?;:");
        if (bareWord.length() < 4 || bareWord.containsAnyOf ("0123456789'") || known.count (bareWord) != 0 || common.count (bareWord) != 0 || names.count (bareWord) != 0)
            continue;
        const int allowed = bareWord.length() < 7 ? 1 : 2;
        String best;
        int bestD = allowed + 1;
        for (const std::set<String>* from : { &known, static_cast<const std::set<String>*> (&names) })
            for (auto& k : *from)
                if (k.length() > 3 && std::abs (k.length() - bareWord.length()) <= allowed)
                    if (const int d = distance (bareWord, k); d < bestD)
                    {
                        bestD = d;
                        best = k;
                    }
        if (best.isNotEmpty())
            w = best + w.substring (bareWord.length());
    }
    return words.joinIntoString (" ");
}
} // namespace bb::assistant
