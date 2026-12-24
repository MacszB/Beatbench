// How often the built-in helper does what a sentence asks for, on sentences it wasn't written for.
// Run by hand: BB_HELPER_BENCH = a file of "sentence TAB what should change", BB_HELPER_SHOW = 1 to list the misses.
#include "assistant/Actions.h"
#include "assistant/Helper.h"
#include "assistant/OfflineAi.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <iostream>
#include <map>
#include <set>

using namespace bb;

namespace
{
using juce::String;
using juce::StringArray;

struct Seen // one difference: any of its labels explains it
{
    String channel; // its name; empty: the whole song
    std::set<String> labels;
    double now = 0;
    String sound {};
};

std::map<String, juce::var> byId (const juce::var& list)
{
    std::map<String, juce::var> m;
    if (const auto* a = list.getArray())
        for (auto& x : *a)
            m[js::get (x, "id").toString()] = x;
    return m;
}
String text (const juce::var& v) { return juce::JSON::toString (v, true); }
double num (const juce::var& v, const char* k) { const auto x = js::get (v, k); return js::isNullish (x) ? 0 : js::toNumber (x); }

std::vector<Seen> differences (const juce::var& a, const juce::var& b)
{
    std::vector<Seen> out;
    const auto was = byId (js::get (a, "channels")), is = byId (js::get (b, "channels"));
    for (auto& [id, c] : is)
    {
        const auto it = was.find (id);
        if (it == was.end())
        {
            out.push_back ({ {}, { "add" }, 0, js::get (c, "type").toString() });
            continue;
        }
        const auto& o = it->second;
        const auto label = js::get (o, "name").toString();
        const auto knob = [&] (const char* field, std::set<String> up, std::set<String> down)
        {
            const double x = num (o, field), y = num (c, field);
            if (std::abs (x - y) > 1e-6)
                out.push_back ({ label, y > x ? up : down, y });
        };
        knob ("vol", { "vol+", "vol=", "punch" }, { "vol-", "vol=" });
        knob ("pan", { "panR" }, { "panL" });
        knob ("rev", { "reverb+" }, { "reverb-" });
        knob ("dly", { "delay+" }, { "delay-" });
        knob ("drv", { "drive+", "punch" }, { "drive-" });
        knob ("wid", { "width+" }, { "width-" });
        knob ("tone", { "bright+", "punch" }, { "bright-" });
        knob ("tune", { "pitch+" }, { "pitch-" });
        knob ("rel", { "longer" }, { "shorter", "punch" });
        knob ("att", { "attack+" }, { "attack-", "punch" });
        for (int i = 0; i < js::get (c, "eq").size(); ++i)
        {
            const double x = js::toNumber (js::get (o, "eq")[i]), y = js::toNumber (js::get (c, "eq")[i]);
            if (std::abs (x - y) > 1e-6)
                out.push_back ({ label, y > x ? std::set<String> { i == 0 ? "low+" : "bright+", "punch" } : std::set<String> { i == 0 ? "low-" : "bright-" }, y });
        }
        if (js::truthy (js::get (o, "mute")) != js::truthy (js::get (c, "mute")))
            out.push_back ({ label, { js::truthy (js::get (c, "mute")) ? "mute" : "unmute" } });
        if (js::truthy (js::get (o, "solo")) != js::truthy (js::get (c, "solo")))
            out.push_back ({ label, { js::truthy (js::get (c, "solo")) ? "solo" : "unsolo" } });
        if (text (js::get (o, "duck")) != text (js::get (c, "duck")))
            out.push_back ({ {}, { "sidechain" } });
        if (js::get (o, "type").toString() != js::get (c, "type").toString())
            out.push_back ({ label, { "sound" }, 0, js::get (c, "type").toString() });
    }
    for (auto& [id, c] : was)
        if (is.count (id) == 0)
            out.push_back ({ js::get (c, "name").toString(), { "delete" } });

    const auto pa = byId (js::get (a, "patterns")), pb = byId (js::get (b, "patterns"));
    for (auto& [id, p] : pb)
    {
        const auto it = pa.find (id);
        if (it == pa.end())
        {
            out.push_back ({ {}, { "newpattern" } });
            continue;
        }
        if (std::abs (num (p, "len") - num (it->second, "len")) > 1e-6)
            out.push_back ({ {}, { "patternlength" } });
        if (text (js::get (p, "groove")) != text (js::get (it->second, "groove")))
            out.push_back ({ {}, { "swing+" } });
        for (auto& [cid, c] : was)
        {
            if (is.count (cid) == 0)
                continue;
            const auto x = js::get (js::get (it->second, "data"), cid), y = js::get (js::get (p, "data"), cid);
            const auto hits = [] (const juce::var& cell)
            {
                std::vector<int> h;
                for (int i = 0; i < js::get (cell, "steps").size(); ++i)
                    if (js::toNumber (js::get (cell, "steps")[i]) > 0)
                        h.push_back (i);
                return h;
            };
            const auto hx = hits (x), hy = hits (y);
            const auto label = js::get (c, "name").toString();
            const auto nx = js::get (x, "notes"), ny = js::get (y, "notes");
            if (hx != hy)
            {
                std::set<String> l { "steps" };
                if (hy.size() > hx.size())
                    l.insert ("steps+");
                if (hy.size() < hx.size())
                    l.insert ("steps-");
                if (hy.empty() && ny.size() == 0)
                    l.insert ("clear");
                out.push_back ({ label, l });
            }
            if (text (nx) != text (ny) && nx.size() + ny.size() > 0)
            {
                std::set<String> l { "notes" };
                if (ny.size() > nx.size())
                    l.insert ("notes+");
                if (ny.size() < nx.size())
                    l.insert ("notes-");
                if (ny.size() == 0)
                    l.insert ("clear");
                if (ny.size() == nx.size())
                {
                    double pitch = 0, length = 0;
                    for (int i = 0; i < nx.size(); ++i)
                    {
                        pitch += num (ny[i], "p") - num (nx[i], "p");
                        length += num (ny[i], "l") - num (nx[i], "l");
                    }
                    if (std::abs (pitch) > .5)
                        l.insert (pitch > 0 ? "pitch+" : "pitch-");
                    if (std::abs (length) > 1e-6)
                        l.insert (length > 0 ? "longer" : "shorter");
                }
                out.push_back ({ label, l });
            }
        }
    }
    const auto song = [&] (const char* key, std::set<String> up, std::set<String> down)
    {
        if (std::abs (num (a, key) - num (b, key)) > 1e-6)
            out.push_back ({ {}, num (b, key) > num (a, key) ? up : down, num (b, key) });
    };
    song ("bpm", { "tempo+", "tempo=" }, { "tempo-", "tempo=" });
    song ("swing", { "swing+" }, { "swing-" });
    song ("master", { "master+" }, { "master-" });
    if (text (js::get (a, "key")) != text (js::get (b, "key")) || js::get (a, "scale").toString() != js::get (b, "scale").toString())
        out.push_back ({ {}, { "key" }, num (b, "key"), js::get (b, "scale").toString() });
    if (text (js::get (a, "clips")) != text (js::get (b, "clips")))
        out.push_back ({ {}, { "song" } });
    if (text (js::get (a, "asc")) != text (js::get (b, "asc")))
        out.push_back ({ {}, { "sidechain" } });
    if (text (js::get (a, "autos")) != text (js::get (b, "autos")))
        out.push_back ({ {}, { "automation" } });
    if (text (js::get (a, "loop")) != text (js::get (b, "loop")))
        out.push_back ({ {}, { "loop" } });
    return out;
}

StringArray group (const String& name)
{
    if (name == "drums") return { "Kick", "Clap", "Closed hat", "Open hat" };
    if (name == "hats") return { "Closed hat", "Open hat" };
    if (name == "melodic") return { "Bass", "Pad", "Lead" };
    if (name == "all") return { "Kick", "Clap", "Closed hat", "Open hat", "Bass", "Pad", "Lead" };
    return { name };
}

struct Outcome
{
    std::vector<Seen> seen;
    std::set<String> did; // play, stop, undo, loop
    bool understood = true;
};

// one alternative ("vol- Pad & delay+ Lead"): everything it asks for happened, and nothing else
bool fits (const String& wanted, const Outcome& o)
{
    if (! o.understood)
        return false;
    std::vector<bool> explained (o.seen.size(), false);
    bool fresh = false, adds = false;
    for (auto& e : StringArray::fromTokens (wanted.replace (" & ", "\n"), "\n", ""))
    {
        const auto effect = e.trim().upToFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf ("=", true, false);
        const auto value = e.trim().fromFirstOccurrenceOf ("=", false, false);
        if (effect == "answer")
        {
            if (! o.seen.empty() || ! o.did.empty())
                return false;
            continue;
        }
        if (effect == "undo" || effect == "play" || effect == "stop")
        {
            if (o.did.count (effect) == 0)
                return false;
            continue;
        }
        int count = 0;
        StringArray who;
        const auto take = [&] (size_t i) { explained[i] = true; ++count; who.addIfNotAlreadyThere (o.seen[i].channel); };
        const auto& cat = model::SoundCatalog::builtIn();
        const auto means = [&cat] (const String& id, const String& word)
        {
            const auto* s = cat.find (id);
            return s != nullptr && (s->name + " " + s->id + " " + s->cat + " " + text (s->tags)).containsIgnoreCase (word);
        };
        if (effect == "add=")
        {
            adds = true;
            for (size_t i = 0; i < o.seen.size(); ++i)
                if (o.seen[i].labels.count ("add") > 0 && means (o.seen[i].sound, value))
                    take (i);
        }
        else if (effect == "key=")
        {
            for (size_t i = 0; i < o.seen.size(); ++i)
                if (o.seen[i].labels.count ("key") > 0 && value.endsWith (o.seen[i].sound)
                    && (! value.contains (" ") || model::keyIndex (value.upToFirstOccurrenceOf (" ", false, false)).value_or (-1) == juce::roundToInt (o.seen[i].now)))
                    take (i);
            for (size_t i = 0; i < o.seen.size(); ++i) // (the notes follow)
                if (count > 0 && o.seen[i].labels.count ("notes") > 0)
                    explained[i] = true;
        }
        else if (effect == "tempo=")
        {
            for (size_t i = 0; i < o.seen.size(); ++i)
                if (o.seen[i].labels.count ("tempo=") > 0 && std::abs (o.seen[i].now - value.getDoubleValue()) < .01)
                    take (i);
        }
        else
        {
            const bool sound = effect == "sound=", level = effect == "vol=";
            const auto target = sound || level ? value.fromFirstOccurrenceOf (" ", false, false) : e.trim().fromFirstOccurrenceOf (" ", false, false);
            const auto word = value.upToFirstOccurrenceOf (" ", false, false);
            const auto members = target.isEmpty() ? StringArray { "" } : group (target);
            for (size_t i = 0; i < o.seen.size(); ++i)
            {
                const auto& s = o.seen[i];
                if (! members.contains (s.channel) || s.labels.count (sound ? "sound" : effect) == 0)
                    continue;
                if (sound && ! means (s.sound, word))
                    continue;
                if (level && std::abs (s.now - word.getDoubleValue() / 100) > .031)
                    continue;
                take (i);
            }
            // (a group's knobs move together; a rhythm may leave some of it as it is, and less of what isn't there is nothing)
            const bool some = effect.startsWith ("steps") || effect.startsWith ("notes") || effect.endsWith ("-");
            if (members.size() > 1 && ! some && who.size() < members.size())
                return false;
            fresh = fresh || effect == "newpattern";
        }
        if (count == 0 && ((effect == "loop" && o.did.count ("loop") > 0) || o.did.count (e.trim()) > 0))
            count = 1;
        if (count == 0)
            return false;
    }
    for (size_t i = 0; i < o.seen.size(); ++i)
        if (! explained[i])
        {
            // (a new beat brings its own channels, tempo, swing and key; a new channel its own part)
            const auto& l = o.seen[i].labels;
            if (fresh && (l.count ("add") > 0 || l.count ("tempo=") > 0 || l.count ("swing+") > 0 || l.count ("swing-") > 0 || l.count ("key") > 0))
                continue;
            if (adds && l.count ("key") > 0)
                continue;
            return false;
        }
    return true;
}
} // namespace

TEST_CASE ("How often the helper does what's asked", "[.helperbench]")
{
    StringArray lines;
    juce::File (juce::SystemStats::getEnvironmentVariable ("BB_HELPER_BENCH", {})).readLines (lines);
    const bool show = juce::SystemStats::getEnvironmentVariable ("BB_HELPER_SHOW", {}).isNotEmpty();
    int right = 0, all = 0, lost = 0, harm = 0;
    for (auto& l : lines)
    {
        if (l.trim().isEmpty())
            continue;
        const auto sentence = l.upToFirstOccurrenceOf ("\t", false, false), rest = l.fromFirstOccurrenceOf ("\t", false, false), wanted = rest.upToFirstOccurrenceOf ("\t", false, false).trim();
        static const std::unique_ptr<assistant::OfflineAi> ai = []() -> std::unique_ptr<assistant::OfflineAi>
        {
            // BB_OFFLINE_AI = its folder: the real thing answers
            const auto f = juce::SystemStats::getEnvironmentVariable ("BB_OFFLINE_AI", {});
            if (f.isEmpty())
                return nullptr;
            auto a = std::make_unique<assistant::OfflineAi> (juce::File (f));
            a->start (juce::SystemStats::getEnvironmentVariable ("BB_OFFLINE_CPU", {}).isEmpty());
            return a;
        }();
        // a third column: what the offline AI made of it, commands between semicolons ("-": it only answered)
        auto commands = rest.fromFirstOccurrenceOf ("\t", false, false).trim();
        if (ai != nullptr)
        {
            const auto got = ai->understand (sentence, model::demo()).commands;
            commands = got.isEmpty() ? String ("-") : got.joinIntoString (";");
        }
        assistant::forgetTalk();
        model::ProjectState st;
        st.setProject (model::demo());
        const auto before = js::deepCopy (st.project());
        juce::Random rnd (3);
        static const int shortOnes = juce::SystemStats::getEnvironmentVariable ("BB_HELPER_SHORT", {}).getIntValue(); // up to this many words: the rules, when they do something
        const bool rules = commands.isEmpty() || (StringArray::fromTokens (sentence, " ", "").size() <= shortOnes && ! assistant::local (sentence, st.project(), rnd).actions.isEmpty());
        assistant::forgetTalk();
        rnd.setSeed (3);
        const auto r = rules ? assistant::local (sentence, st.project(), rnd) : commands == "-" ? assistant::LocalReply { "(an answer)", {} } : assistant::carryOut (StringArray::fromTokens (commands, ";", ""), st.project(), rnd);
        Outcome o;
        assistant::Hooks hooks;
        hooks.setMetronome = [] (bool) {};
        hooks.undo = [&o] (bool) { o.did.insert ("undo"); };
        hooks.play = [&o] { o.did.insert ("play"); };
        hooks.stop = [&o] { o.did.insert ("stop"); };
        const auto x = assistant::run (st, r.actions, hooks);
        for (auto& a : r.actions)
            if (js::get (a, "do").toString() == "loop")
                o.did.insert ("loop");
            else if (js::get (a, "do").toString() == "steps") // (already so)
                o.did.insert ("steps " + js::get (model::findCh (st.project(), js::get (a, "channel")), "name").toString());
        o.seen = differences (before, st.project());
        o.understood = ! r.say.startsWith ("I didn't understand");
        bool ok = false;
        for (auto& w : StringArray::fromTokens (wanted.replace (" | ", "\n"), "\n", ""))
            ok = ok || fits (w, o);
        ++all;
        right += ok ? 1 : 0;
        const bool nothing = o.seen.empty() && o.did.empty();
        lost += ! ok && nothing ? 1 : 0;
        harm += ! ok && ! nothing ? 1 : 0;
        if (! ok && show)
            std::cout << "> " << sentence << "\n   want " << wanted.substring (0, 110) << "\n   [" << x.done.joinIntoString (" | ").substring (0, 160) << "] " << r.say.replace ("\n", " ").substring (0, 130) << "\n";
    }
    std::cout << "RIGHT " << right << " of " << all << "; did nothing useful " << lost << "; did something else " << harm << "\n";
}

// what the AI is told about the demo project, for scoring it outside the app
TEST_CASE ("Prints the demo's channels", "[.helperdemo]")
{
    const auto S = model::demo();
    for (auto& c : *js::get (S, "channels").getArray())
        std::cout << js::get (c, "name").toString() << "\t" << js::get (c, "type").toString() << "\t" << num (c, "vol") << "\n";
    std::cout << "bpm " << num (S, "bpm") << " key " << text (js::get (S, "key")) << " " << text (js::get (S, "scale")) << "\n";
}
