#include "assistant/Prompt.h"
#include "model/PatternMix.h"

#include "model/Portamento.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"
#include "model/SoundCatalog.h"
#include "model/SoundLibrary.h"
#include "sampler/SampleStore.h"

#include <BinaryData.h>

#include <cmath>
#include <regex>

namespace bb::assistant
{
namespace
{
double r2 (double v) { return std::round (v * 100) / 100; }
juce::String dot() { return juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")); }

// a sampler channel in a few words (assistant.js smpDesc)
juce::String smpDesc (const juce::var& c, const UiInfo& ui)
{
    const auto m = js::get (c, "smp");
    const auto sid = js::get (m, "sid").toString();
    if (sid.isEmpty())
        return "sampler (empty: no sound yet)";
    auto& store = sampler::SampleStore::shared();
    const auto i = store.find (sid);
    const auto* it = ui.library != nullptr ? ui.library->bySid (sid) : nullptr;
    juce::StringArray bits { "root " + model::sciName (static_cast<int> (js::toNumber (m, "root"))) };
    if (i != nullptr)
    {
        const double dur = i->seconds();
        bits.add (juce::String (dur, 2) + " s, plays " + juce::String (js::toNumber (m, "s") * dur, 2) + "-" + juce::String (js::toNumber (m, "e") * dur, 2) + " s");
    }
    if (js::truthy (js::get (m, "rev")))
        bits.add ("reversed");
    if (js::truthy (js::get (m, "loop")))
        bits.add ("looped");
    if (js::truthy (js::get (js::get (m, "env"), "on")))
        bits.add ("envelope");
    if (js::truthy (js::get (m, "cut")))
        bits.add ("cuts itself");
    const auto fit = js::get (m, "fit");
    if (const double b = js::toNumber (fit, "beats"); b != 0)
        bits.add ("fitted to " + (b < 0 ? juce::String ("the nearest beats") : juce::String (b) + " beats") + " by " + js::get (fit, "mode").toString());
    if (const auto ft = js::get (js::get (m, "flt"), "type").toString(); ft.isNotEmpty() && ft != "off")
        bits.add (ft + " filter");
    const auto sl = js::get (m, "sl");
    if (js::truthy (js::get (sl, "on")))
    {
        const int n = js::get (sl, "pts").isArray() ? js::get (sl, "pts").getArray()->size() : 0;
        const int root = static_cast<int> (js::toNumber (m, "root"));
        bits.add ("chopped into " + juce::String (n + 1) + " slices on " + model::sciName (root) + "-" + model::sciName (root + n));
    }
    const auto name = it != nullptr ? it->name : js::truthy (js::get (m, "name")) ? js::get (m, "name").toString() : juce::String ("sample");
    return "sampler: " + name + (! store.has (sid) ? " (its audio is missing on this computer)" : "") + " (" + bits.joinIntoString (", ") + ")";
}

juce::String stepsText (const juce::var& steps, double full)
{
    juce::String s;
    if (auto* a = steps.getArray())
        for (auto& v : *a)
        {
            const double x = js::toNumber (v);
            s << (x >= full ? "x" : x > 0 ? "o" : "-");
        }
    return s;
}
} // namespace

juce::String rules()
{
    static const juce::String text = []
    {
        juce::String t = juce::String::fromUTF8 (BinaryData::assistantrules_txt, BinaryData::assistantrules_txtSize);
        const auto& cat = model::SoundCatalog::builtIn();
        juce::StringArray lines;
        for (auto& c : cat.categories())
        {
            juce::StringArray names;
            for (auto* s : cat.inCategory (c.name))
                names.add (cat.shortName (s->id) + (s->organic() ? "*" : ""));
            lines.add (c.name + ": " + names.joinIntoString (", "));
        }
        t = t.replace ("{{SOUND_COUNT}} synthesized sounds;", "{{SOUND_COUNT}} sounds, synthesized or, marked *, recorded from real instruments (organic; prefer these when real, acoustic or natural sounds are asked for);");
        // (Glide is in this version only: the web app has none)
        t = t.replace ("\"attack\":0-1,\"release\":0-1,\"eq\"", "\"attack\":0-1,\"release\":0-1,\"glide\":0-1000 ms (0 off; a melodic channel plays one note at a time and notes that touch or overlap slide into each other: 80-200 for a crying lead or 808 slides),\"legato\":bool,\"eq\"");
        return t.replace ("{{SOUND_COUNT}}", juce::String (static_cast<int> (cat.all().size()))).replace ("{{SOUND_CATALOG}}", lines.joinIntoString ("\n"));
    }();
    return text;
}

juce::var summary (const juce::var& S, const UiInfo& ui)
{
    using js::get, js::set, js::toNumber, js::truthy;
    const auto& cat = model::SoundCatalog::builtIn();
    auto o = js::object();
    set (o, "tempo", get (S, "bpm"));
    set (o, "swing", get (S, "swing"));
    set (o, "mode", get (S, "mode"));
    const auto scale = get (S, "scale").toString();
    set (o, "key", scale == "off" || scale.isEmpty() ? juce::var() : juce::var (model::noteNames()[static_cast<size_t> (static_cast<int> (toNumber (S, "key")) % 12)] + " " + scale));
    set (o, "currentPattern", get (model::curPat (S), "name"));
    const auto sel = model::chan (S, get (S, "sel"));
    set (o, "selectedChannel", truthy (sel) ? get (sel, "name") : juce::var());
    set (o, "frontWindow", ui.frontWindow);
    juce::Array<juce::var> wins;
    for (auto& w : ui.openWindows)
        wins.add (w);
    set (o, "openWindows", wins);
    // the channels
    juce::Array<juce::var> chans;
    int ix = 0;
    if (auto* cs = get (S, "channels").getArray())
        for (auto& c : *cs)
        {
            ++ix;
            auto r = js::object();
            set (r, "name", get (c, "name"));
            const auto type = get (c, "type").toString();
            juce::String sound;
            if (type == "sampler")
                sound = smpDesc (c, ui);
            else if (type == "vocal")
            {
                const auto vox = get (c, "vox");
                const auto harm = get (vox, "harm");
                sound = "vocal track (" + get (vox, "preset").toString() + (truthy (get (get (vox, "tune"), "on")) ? ", auto-tune on" : "")
                      + (truthy (harm) && (get (harm, "a").toString() != "off" || get (harm, "b").toString() != "off") ? ", harmonies" : "")
                      + (truthy (get (get (vox, "clean"), "on")) ? ", noise cancel on" : "") + ")";
            }
            else if (const auto* s = cat.find (type))
                sound = s->cat + ": " + s->name;
            else
                sound = type;
            set (r, "sound", sound);
            set (r, "insert", ix);
            const auto mix = model::mixOf (S, model::stripIn (S, get (c, "id").toString())); // as the open pattern hears it
            set (r, "vol", r2 (toNumber (mix, "vol")));
            set (r, "pan", r2 (toNumber (mix, "pan")));
            set (r, "reverb", r2 (toNumber (mix, "rev")));
            set (r, "delay", r2 (toNumber (mix, "dly")));
            if (const double v = r2 (toNumber (mix, "drv")); v != 0)
                set (r, "drive", v);
            if (const double v = r2 (toNumber (mix, "wid")); v != 0)
                set (r, "width", v);
            if (const double v = toNumber (c, "tune"); v != 0)
                set (r, "tune", v);
            if (const double v = model::glideOf (c); v > 0)
                set (r, "glide", std::round (v * 1000));
            if (const auto d = get (c, "duck"); truthy (d) && truthy (get (d, "src")))
                if (const auto src = model::chan (S, get (d, "src")); truthy (src))
                    set (r, "duckedBy", get (src, "name"));
            if (truthy (get (c, "mute")))
                set (r, "muted", true);
            if (truthy (get (c, "solo")))
                set (r, "solo", true);
            chans.add (r);
        }
    set (o, "channels", chans);
    auto master = js::object();
    set (master, "vol", get (S, "master"));
    set (master, "width", get (S, "mwid"));
    set (master, "clip", get (get (S, "clip"), "mode"));
    set (o, "master", master);
    juce::Array<juce::var> autos;
    if (auto* as = get (S, "autos").getArray())
        for (auto& a : *as)
        {
            auto r = js::object();
            set (r, "lane", model::autoName (S, a));
            set (r, "points", get (a, "pts").isArray() ? get (a, "pts").getArray()->size() : 0);
            autos.add (r);
        }
    set (o, "automation", autos);
    // the patterns and what's in them
    juce::Array<juce::var> pats;
    if (auto* ps = get (S, "patterns").getArray())
        for (auto& p : *ps)
        {
            auto r = js::object();
            set (r, "name", get (p, "name"));
            set (r, "length", get (p, "len"));
            const auto g = get (p, "groove");
            if (truthy (g) && get (g, "type").toString() != "none" && get (g, "type").toString().isNotEmpty())
                set (r, "groove", get (g, "type").toString() + " " + juce::String (juce::roundToInt (toNumber (g, "amt") * 100)) + "%");
            juce::Array<juce::var> content;
            if (auto* data = get (p, "data").getDynamicObject())
                for (auto& [id, d] : data->getProperties())
                {
                    const auto c = model::chan (S, id.toString());
                    if (! truthy (c))
                        continue;
                    auto e = js::object();
                    set (e, "channel", get (c, "name"));
                    bool any = false;
                    bool hit = false;
                    if (auto* st = get (d, "steps").getArray())
                        for (auto& v : *st)
                            hit = hit || toNumber (v) != 0;
                    if (hit)
                    {
                        set (e, "steps", stepsText (get (d, "steps"), .75));
                        any = true;
                    }
                    if (auto* ns = get (d, "notes").getArray(); ns != nullptr && ! ns->isEmpty())
                    {
                        juce::Array<juce::var> notes;
                        for (int k = 0; k < std::min (64, ns->size()); ++k)
                        {
                            const auto& n = ns->getReference (k);
                            juce::Array<juce::var> row { model::sciName (static_cast<int> (toNumber (n, "p"))), get (n, "s"), get (n, "l"),
                                                         r2 (js::isNullish (get (n, "v")) ? .8 : toNumber (n, "v")) };
                            if (truthy (get (n, "b")))
                                row.add (get (n, "b"));
                            notes.add (row);
                        }
                        set (e, "notes", notes);
                        any = true;
                    }
                    if (any)
                        content.add (e);
                }
            set (r, "content", content);
            pats.add (r);
        }
    set (o, "patterns", pats);
    // the playlist
    juce::Array<juce::var> clips;
    if (auto* ks = get (S, "clips").getArray())
        for (int k = 0; k < std::min (80, ks->size()); ++k)
        {
            const auto& c = ks->getReference (k);
            auto r = js::object();
            if (truthy (get (c, "a")))
            {
                set (r, "vocalTake", get (model::take (S, get (c, "a")), "name"));
                set (r, "track", toNumber (c, "t") + 1);
                set (r, "bar", std::round ((toNumber (c, "s") / 16 + 1) * 1000) / 1000);
                set (r, "seconds", r2 (model::clipSec (S, c)));
            }
            else
            {
                set (r, "pattern", get (model::pat (S, get (c, "p")), "name"));
                set (r, "track", toNumber (c, "t") + 1);
                set (r, "bar", toNumber (c, "s") / 16 + 1);
                set (r, "bars", model::clipLen (S, c) / 16);
                if (truthy (get (c, "off")))
                    set (r, "startsAtStep", get (c, "off"));
            }
            clips.add (r);
        }
    set (o, "playlist", clips);
    if (auto* tk = get (S, "takes").getArray(); tk != nullptr && ! tk->isEmpty())
    {
        juce::Array<juce::var> takes;
        for (auto& t : *tk)
        {
            auto r = js::object();
            set (r, "name", get (t, "name"));
            set (r, "track", get (model::chan (S, get (t, "ch")), "name"));
            set (r, "seconds", std::round (toNumber (t, "dur") * 10) / 10);
            takes.add (r);
        }
        set (o, "vocalTakes", takes);
    }
    // the automatic sidechain
    if (truthy (get (get (S, "asc"), "on")))
    {
        const auto a = model::ascOf (S);
        auto r = js::object();
        set (r, "summary", model::ascSummary (S));
        set (r, "preset", get (a, "preset"));
        set (r, "depth", r2 (toNumber (a, "amt")));
        set (r, "lengthSteps", get (a, "len"));
        set (r, "shape", get (a, "shape"));
        const auto src = get (a, "src").toString();
        if (src == "auto")
            set (r, "trigger", "kick");
        else if (src == "rhythm")
            set (r, "trigger", stepsText (get (a, "steps"), .99));
        else
        {
            juce::Array<juce::var> names;
            for (auto& c : model::ascSources (S, a))
                names.add (get (c, "name"));
            set (r, "trigger", names);
        }
        set (r, "band", get (a, "band"));
        if (get (a, "band").toString() != "full")
            set (r, "crossover", get (a, "xover"));
        const auto ap = get (a, "ap");
        if (truthy (get (ap, "on")))
        {
            auto apo = js::object();
            set (apo, "feel", truthy (get (ap, "feel")) ? get (ap, "feel") : juce::var ("groove"));
            juce::Array<juce::var> owns;
            const auto locks = get (ap, "locks");
            if (truthy (get (locks, "shape")))
                owns.add ("curve and length");
            if (auto* lc = get (locks, "chans").getDynamicObject())
                for (auto& [id, v] : lc->getProperties())
                    if (const auto c = model::chan (S, id.toString()); truthy (c))
                        owns.add (get (c, "name"));
            set (apo, "userOwns", owns);
            set (r, "autopilot", apo);
        }
        else
            set (r, "autopilot", "off");
        set (o, "autoSidechain", r);
    }
    else
        set (o, "autoSidechain", "off");
    // My sounds
    if (ui.library != nullptr && ! ui.library->allItems().empty())
    {
        auto r = js::object();
        set (r, "count", static_cast<int> (ui.library->allItems().size()));
        juce::Array<juce::var> names;
        for (auto& it : ui.library->allItems())
        {
            if (names.size() >= 60)
                break;
            names.add (it.folder.isNotEmpty() ? ui.library->path (it.folder) + "/" + it.name : it.name);
        }
        set (r, "sounds", names);
        set (o, "mySounds", r);
    }
    if (const auto lp = get (S, "loop"); truthy (lp))
    {
        auto r = js::object();
        set (r, "fromBar", toNumber (lp, "a") / 16 + 1);
        set (r, "toBar", toNumber (lp, "b") / 16 + 1);
        set (o, "loop", r);
    }
    else
        set (o, "loop", juce::var());
    // the musical graph: its lines by number, as they can be changed
    if (const auto g = js::isObject (ui.graph) ? ui.graph : get (S, "graph"); js::isObject (g))
    {
        auto r = js::object();
        for (auto* k : { "title", "bars", "bpm" })
            set (r, k, get (g, k));
        juce::Array<juce::var> lines;
        if (auto* ls = get (g, "lines").getArray())
            for (int i = 0; i < ls->size(); ++i)
            {
                const auto l = js::deepCopy ((*ls)[i]);
                set (l, "line", static_cast<double> (i + 1));
                lines.add (l);
            }
        set (r, "lines", lines);
        set (o, "graph", r);
    }
    set (o, "metronome", ui.metronome);
    juce::Array<juce::var> tracks;
    if (auto* ts = get (S, "tracks").getArray())
        for (auto& t : *ts)
            tracks.add (get (t, "name"));
    set (o, "tracks", tracks);
    return o;
}

bool researchCue (const juce::String& text)
{
    static const std::wregex re (
        LR"(\b(style of|in the style|inspired|inspiration|sounds? like|vibe of|research|look up|looks? up|similar to|reference track|à la|a la|song|track|artist|album|band|producer|rapper|singer|remix of)\b|\b(beat|drums?|bass|chords?|melody|groove|something|vibe|style|production|mix)\s+like\b|["“‘][^"“”‘’]{2,}["”’])",
        std::regex::ECMAScript | std::regex::icase);
    const auto w = text.toWideCharPointer();
    return std::regex_search (std::wstring (w), re);
}

juce::String tierFor (const juce::String& text, bool research)
{
    static const std::wregex re (LR"(make|write|create|generate|compose|chord|progress|melod|beat|bass|drum|groove|idea|arrang|song|pattern|fill|variat|remix|harmon|hook|riff)",
                                 std::regex::ECMAScript | std::regex::icase);
    return research || std::regex_search (std::wstring (text.toWideCharPointer()), re) ? "default" : "quick";
}

std::vector<Message> buildInput (const juce::String& text, const juce::String& mode, const std::vector<Message>& history, const juce::String& replyLen,
                                 const juce::var& S, const UiInfo& ui)
{
    // the last ten turns before this one, starting with the user's
    std::vector<Message> prior (history.begin(), history.end());
    if (! prior.empty())
        prior.pop_back();
    if (prior.size() > 10)
        prior.erase (prior.begin(), prior.end() - 10);
    while (! prior.empty() && prior.front().role != "user")
        prior.erase (prior.begin());
    const juce::String extra = mode == "research"
                                   ? "RESEARCH: Use web search to look up the artists, songs or genres in the user's message: tempo, key or mode, drum groove and swing, chord language, bass and sound design, instrumentation and arrangement. Start your reply with 2-4 short bullets of what you found (approximate values are fine), then make original parts in that spirit and say in a sentence what you made. Search only for the music itself; never put project details into searches.\n\n"
                               : mode == "memory" ? "Web search is not available here, so answer about any artist or song from your own knowledge and say so in a few words.\n\n"
                                                  : "";
    const juce::String style = replyLen == "short" ? "ANSWER LENGTH: the user wants short answers: two or three sentences unless they ask for more.\n\n"
                             : replyLen == "long"  ? "ANSWER LENGTH: the user likes detailed answers: explain the why and give examples.\n\n"
                                                   : "";
    std::vector<Message> out { { "user", rules() } };
    out.insert (out.end(), prior.begin(), prior.end());
    out.push_back ({ "user", extra + style + "PROJECT RIGHT NOW:\n" + juce::JSON::toString (summary (S, ui), true) + "\n\nUSER MESSAGE:\n" + text });
    return out;
}

Split split (const juce::String& text)
{
    static const std::wregex start (LR"(```\s*(actions|json))", std::regex::ECMAScript | std::regex::icase);
    const std::wstring w (text.toWideCharPointer());
    std::wsmatch m;
    if (! std::regex_search (w, m, start))
    {
        // a fence still being written at the end goes too
        static const std::wregex tail (LR"(`{1,3}[a-z]*\s*$)", std::regex::ECMAScript | std::regex::icase);
        return { juce::String (std::regex_replace (w, tail, L"").c_str()).trim(), {}, false };
    }
    const auto i = static_cast<size_t> (m.position (0));
    auto rest = w.substr (i + static_cast<size_t> (m.length (0)));
    if (const auto j = rest.find (L"```"); j != std::wstring::npos)
        rest = rest.substr (0, j);
    return { juce::String (w.substr (0, i).c_str()).trim(), juce::String (rest.c_str()).trim(), true };
}

juce::Array<juce::var> parseActs (const juce::String& raw)
{
    if (raw.isEmpty())
        return {};
    const auto tryP = [] (const juce::String& s) -> std::optional<juce::var>
    {
        juce::var v;
        if (juce::JSON::parse (s, v).wasOk() && ! v.isVoid())
            return v;
        return std::nullopt;
    };
    auto v = tryP (raw);
    if (! v)
    {
        static const std::wregex trailing (LR"(,\s*([\]}]))");
        v = tryP (juce::String (std::regex_replace (std::wstring (raw.toWideCharPointer()), trailing, L"$1").c_str()));
    }
    if (! v)
    {
        const int a = raw.indexOfChar ('['), b = raw.lastIndexOfChar (']');
        if (a >= 0 && b > a)
            v = tryP (raw.substring (a, b + 1));
    }
    if (! v)
        return {};
    juce::var list = *v;
    if (! list.isArray())
        list = js::get (list, "actions").isArray() ? js::get (list, "actions") : juce::var (juce::Array<juce::var> { list });
    juce::Array<juce::var> out;
    for (auto& x : *list.getArray())
        if (x.isObject())
            out.add (x);
    return out;
}
} // namespace bb::assistant
