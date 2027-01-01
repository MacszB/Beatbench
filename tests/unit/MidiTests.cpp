#include "midi/MidiFile.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <iostream>

using namespace bb;

namespace
{
// the project with ids as positions (tools/make-midi-fixtures.mjs normal())
juce::var normal (const juce::var& S)
{
    std::map<juce::String, juce::String> ci, pi;
    const auto* chans = js::get (S, "channels").getArray();
    const auto* pats = js::get (S, "patterns").getArray();
    for (int i = 0; i < chans->size(); ++i)
        ci[js::get (chans->getReference (i), "id").toString()] = "c" + juce::String (i);
    for (int i = 0; i < pats->size(); ++i)
        pi[js::get (pats->getReference (i), "id").toString()] = "p" + juce::String (i);
    const auto idOr = [] (const std::map<juce::String, juce::String>& m, const juce::var& id) { auto it = m.find (id.toString()); return it != m.end() ? juce::var (it->second) : juce::var(); };
    auto o = js::object();
    for (auto k : { "bpm", "swing", "key", "scale", "mode", "start", "bars" })
        js::set (o, k, js::get (S, k));
    js::set (o, "cur", idOr (pi, js::get (S, "cur")));
    js::set (o, "sel", idOr (ci, js::get (S, "sel")));
    juce::Array<juce::var> cs, ps, ks, ts;
    for (auto& c : *chans)
    {
        auto x = js::object();
        for (auto k : { "type", "name", "color" })
            js::set (x, k, js::get (c, k));
        cs.add (x);
    }
    for (auto& p : *pats)
    {
        auto x = js::object();
        js::set (x, "name", js::get (p, "name"));
        js::set (x, "len", js::get (p, "len"));
        js::set (x, "color", js::isNullish (js::get (p, "color")) ? juce::var() : js::get (p, "color"));
        auto data = js::object();
        if (auto* d = js::get (p, "data").getDynamicObject())
            for (auto& prop : d->getProperties())
            {
                const auto& cell = prop.value;
                bool any = false;
                if (auto* st = js::get (cell, "steps").getArray())
                    for (auto& v : *st)
                        any = any || js::truthy (v);
                const auto notes = js::get (cell, "notes");
                if (! any && notes.size() == 0)
                    continue;
                auto c = js::object();
                js::set (c, "steps", js::get (cell, "steps"));
                juce::Array<juce::var> ns;
                if (auto* a = notes.getArray())
                    for (auto& n : *a)
                    {
                        auto y = js::object();
                        for (auto k : { "p", "s", "l", "v" })
                            js::set (y, k, js::get (n, k));
                        js::set (y, "b", js::isNullish (js::get (n, "b")) ? juce::var (0) : js::get (n, "b"));
                        ns.add (y);
                    }
                js::set (c, "notes", ns);
                js::set (data, ci[prop.name.toString()], c);
            }
        js::set (x, "data", data);
        ps.add (x);
    }
    for (auto& k : *js::get (S, "clips").getArray())
    {
        auto x = js::object();
        js::set (x, "t", js::get (k, "t"));
        js::set (x, "s", js::get (k, "s"));
        js::set (x, "p", idOr (pi, js::get (k, "p")));
        js::set (x, "a", js::truthy (js::get (k, "a")) ? juce::var ("take") : juce::var());
        ks.add (x);
    }
    for (auto& t : *js::get (S, "tracks").getArray())
        ts.add (js::get (t, "name"));
    js::set (o, "channels", cs);
    js::set (o, "patterns", ps);
    js::set (o, "clips", ks);
    js::set (o, "tracks", ts);
    return o;
}

// the first difference between two JSON values (numbers within 1e-9), or empty
juce::String diff (const juce::var& a, const juce::var& b, const juce::String& at)
{
    if ((a.isInt() || a.isInt64() || a.isDouble()) && (b.isInt() || b.isInt64() || b.isDouble()))
        return std::abs (static_cast<double> (a) - static_cast<double> (b)) < 1e-9 ? juce::String() : at + ": web " + a.toString() + ", native " + b.toString();
    if (a.isBool() || b.isBool())
        return static_cast<bool> (a) == static_cast<bool> (b) && a.isBool() == b.isBool() ? juce::String() : at + ": web " + a.toString() + ", native " + b.toString();
    if (a.isArray() || b.isArray())
    {
        if (a.size() != b.size())
            return at + ": web has " + juce::String (a.size()) + " items, native " + juce::String (b.size());
        for (int i = 0; i < a.size(); ++i)
            if (auto d = diff (a[i], b[i], at + "[" + juce::String (i) + "]"); d.isNotEmpty())
                return d;
        return {};
    }
    if (a.isObject() || b.isObject())
    {
        auto* x = a.getDynamicObject();
        auto* y = b.getDynamicObject();
        if (x == nullptr || y == nullptr)
            return at + ": web " + juce::JSON::toString (a, true) + ", native " + juce::JSON::toString (b, true);
        for (auto& p : x->getProperties())
            if (auto d = diff (p.value, y->getProperty (p.name), at + "." + p.name.toString()); d.isNotEmpty())
                return d;
        for (auto& p : y->getProperties())
            if (! x->hasProperty (p.name))
                return at + "." + p.name.toString() + ": only native has it";
        return {};
    }
    if (a.isVoid() && b.isVoid())
        return {};
    return a.toString() == b.toString() && a.isVoid() == b.isVoid() ? juce::String() : at + ": web " + a.toString() + ", native " + b.toString();
}
} // namespace

TEST_CASE ("MIDI files import as the web app imports them", "[midi]")
{
    const auto dir = juce::File (BB_FIXTURES_DIR).getChildFile ("midi");
    const auto fx = juce::JSON::parse (dir.getChildFile ("midi-imports.json"));
    REQUIRE (fx["imports"].size() >= 2);
    for (auto& imp : *fx["imports"].getArray())
    {
        const auto name = imp["file"].toString();
        INFO (name);
        juce::MemoryBlock bytes;
        REQUIRE (dir.getChildFile (name).loadFileAsData (bytes));
        midi::File m;
        REQUIRE (midi::parse (bytes, m).wasOk());
        auto S = model::blank (16, 120);
        auto parts = midi::partsOf (m, 120);
        for (auto& pt : parts)
            pt.dest = midi::guess (pt);
        // the parts and what each becomes
        REQUIRE (static_cast<int> (parts.size()) == imp["parts"].size());
        for (size_t i = 0; i < parts.size(); ++i)
        {
            CHECK (parts[i].label == imp["parts"][static_cast<int> (i)]["label"].toString());
            CHECK (parts[i].dest == imp["parts"][static_cast<int> (i)]["dest"].toString());
            CHECK (static_cast<int> (parts[i].notes.size()) == static_cast<int> (imp["parts"][static_cast<int> (i)]["notes"]));
        }
        midi::Options o;
        o.name = name;
        o.tempo = m.tempo.has_value();
        o.key = m.key.has_value();
        const bool long16 = midi::barsOf (m, 120) > 16;
        o.group = long16 ? "parts" : "together";
        o.place = long16;
        o.trim = true;
        const auto r = midi::import (S, m, parts, o);
        CHECK (r.err.isEmpty());
        CHECK (r.patterns == static_cast<int> (imp["result"]["patterns"]));
        CHECK (r.channels == static_cast<int> (imp["result"]["channels"]));
        CHECK (r.notes == static_cast<int> (imp["result"]["notes"]));
        const auto d = diff (imp["project"], normal (S), "project");
        INFO (d);
        CHECK (d.isEmpty());
    }
}

TEST_CASE ("a broken or empty MIDI file says why", "[midi]")
{
    midi::File m;
    CHECK (midi::parse (juce::MemoryBlock ("hello", 5), m).failed());
    const uint8_t cut[] = { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 1, 0 };
    CHECK (midi::parse (juce::MemoryBlock (cut, sizeof (cut)), m).failed());
}

// bb-tests.exe "[.midifile]" with BB_MIDI_FILE=<file>: what an import of it puts where
TEST_CASE ("what a MIDI file becomes", "[.midifile]")
{
    const juce::File f (juce::SystemStats::getEnvironmentVariable ("BB_MIDI_FILE", {}));
    juce::MemoryBlock data;
    REQUIRE (f.loadFileAsData (data));
    midi::File m;
    REQUIRE (midi::parse (data, m).wasOk());
    auto S = model::blank (16, 133);
    auto parts = midi::partsOf (m, 133);
    for (auto& pt : parts)
        pt.dest = midi::guess (pt);
    midi::Options o;
    o.place = o.tempo = true;
    o.group = "parts";
    o.name = f.getFileNameWithoutExtension();
    const auto r = midi::import (S, m, parts, o);
    std::cout << "parts " << parts.size() << ", patterns " << r.patterns << ", sections " << r.sections << ", error '" << r.err << "'\n";
    std::map<int, int> per;
    for (auto& k : *js::get (S, "clips").getArray())
        ++per[static_cast<int> (js::toNumber (k, "t"))];
    int i = 0;
    for (auto& t : *js::get (S, "tracks").getArray())
        std::cout << "  " << js::get (t, "name").toString() << ": " << per[i++] << " clips\n";
}
