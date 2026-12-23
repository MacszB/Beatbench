#include "midi/MidiFile.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <cmath>
#include <regex>
#include <set>

namespace bb::midi
{
const char* const gmNames[128] = {
    "Acoustic Grand Piano", "Bright Acoustic Piano", "Electric Grand Piano", "Honky-tonk Piano", "Electric Piano 1", "Electric Piano 2", "Harpsichord", "Clavinet",
    "Celesta", "Glockenspiel", "Music Box", "Vibraphone", "Marimba", "Xylophone", "Tubular Bells", "Dulcimer",
    "Drawbar Organ", "Percussive Organ", "Rock Organ", "Church Organ", "Reed Organ", "Accordion", "Harmonica", "Tango Accordion",
    "Nylon Guitar", "Steel Guitar", "Jazz Guitar", "Clean Electric Guitar", "Muted Guitar", "Overdriven Guitar", "Distortion Guitar", "Guitar Harmonics",
    "Acoustic Bass", "Finger Bass", "Pick Bass", "Fretless Bass", "Slap Bass 1", "Slap Bass 2", "Synth Bass 1", "Synth Bass 2",
    "Violin", "Viola", "Cello", "Contrabass", "Tremolo Strings", "Pizzicato Strings", "Orchestral Harp", "Timpani",
    "String Ensemble 1", "String Ensemble 2", "Synth Strings 1", "Synth Strings 2", "Choir Aahs", "Voice Oohs", "Synth Voice", "Orchestra Hit",
    "Trumpet", "Trombone", "Tuba", "Muted Trumpet", "French Horn", "Brass Section", "Synth Brass 1", "Synth Brass 2",
    "Soprano Sax", "Alto Sax", "Tenor Sax", "Baritone Sax", "Oboe", "English Horn", "Bassoon", "Clarinet",
    "Piccolo", "Flute", "Recorder", "Pan Flute", "Blown Bottle", "Shakuhachi", "Whistle", "Ocarina",
    "Square Lead", "Sawtooth Lead", "Calliope Lead", "Chiff Lead", "Charang Lead", "Voice Lead", "Fifths Lead", "Bass + Lead",
    "New Age Pad", "Warm Pad", "Polysynth Pad", "Choir Pad", "Bowed Pad", "Metallic Pad", "Halo Pad", "Sweep Pad",
    "Rain FX", "Soundtrack FX", "Crystal FX", "Atmosphere FX", "Brightness FX", "Goblins FX", "Echoes FX", "Sci-fi FX",
    "Sitar", "Banjo", "Shamisen", "Koto", "Kalimba", "Bagpipe", "Fiddle", "Shanai",
    "Tinkle Bell", "Agogo", "Steel Drums", "Woodblock", "Taiko Drum", "Melodic Tom", "Synth Drum", "Reverse Cymbal",
    "Guitar Fret Noise", "Breath Noise", "Seashore", "Bird Tweet", "Telephone Ring", "Helicopter", "Applause", "Gunshot" };

namespace
{
double jsRound (double x) { return std::floor (x + .5); } // Math.round
double q8 (double x) { return jsRound (x * 8) / 8; }

// midi.js text: UTF-8 when it is, else one byte a character; control characters become spaces
juce::String text (const uint8_t* d, size_t n)
{
    juce::String s = juce::CharPointer_UTF8::isValidString (reinterpret_cast<const char*> (d), static_cast<int> (n))
                         ? juce::String::fromUTF8 (reinterpret_cast<const char*> (d), static_cast<int> (n))
                         : [&] { juce::String x; for (size_t i = 0; i < n; ++i) x += juce::String::charToString (static_cast<juce::juce_wchar> (d[i])); return x; }();
    juce::String out;
    bool space = false;
    for (auto c : s)
    {
        const bool ws = c < 0x20 || c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if (ws)
            space = true;
        else
        {
            if (space && out.isNotEmpty())
                out += " ";
            space = false;
            out += juce::String::charToString (c);
        }
    }
    return out;
}

struct Piece
{
    const char* label;
    const char* snd;
    const char* cat;
    bool pitched;
};
const std::map<juce::String, Piece>& pieces()
{
    static const std::map<juce::String, Piece> p {
        { "kick", { "Kick", "Punchy Kick", "Kicks", false } }, { "snare", { "Snare", "Snare", "Snares", false } }, { "clap", { "Clap", "Clap", "Claps", false } },
        { "rim", { "Rim", "Side Stick", "Rims & Snaps", false } }, { "hat", { "Hi-hat", "Closed hat", "Hats", false } },
        { "openhat", { "Open hat", "Open hat", "Open Hats", false } }, { "crash", { "Crash", "Crash", "Cymbals", false } }, { "ride", { "Ride", "Ride", "Cymbals", false } },
        { "bell", { "Ride bell", "Ride Bell", "Cymbals", false } }, { "tom", { "Toms", "Tom", "Toms", true } }, { "tamb", { "Tambourine", "Tambourine", "Percussion", false } },
        { "cowbell", { "Cowbell", "Cowbell", "Percussion", false } }, { "bongo", { "Bongos", "Bongo High", "Percussion", true } },
        { "conga", { "Congas", "Conga High", "Percussion", true } }, { "timbale", { "Timbales", "Timbale", "Percussion", true } },
        { "agogo", { "Agogo", "Agogo High", "Percussion", true } }, { "shaker", { "Shaker", "Shaker", "Percussion", false } },
        { "wood", { "Woodblock", "Woodblock", "Percussion", true } }, { "clave", { "Clave", "Clave", "Percussion", false } },
        { "triangle", { "Triangle", "Triangle", "Percussion", false } }, { "guiro", { "Guiro", "Guiro", "Percussion", false } },
        { "whistle", { "Whistle", "Whistle", "Percussion", false } }, { "perc", { "Percussion", "Hand Drum", "Percussion", true } } };
    return p;
}
// the order midi.js lists the pieces in (PIECES' key order)
const std::vector<juce::String>& pieceOrder()
{
    static const std::vector<juce::String> o { "kick", "snare", "clap", "rim", "hat", "openhat", "crash", "ride", "bell", "tom", "tamb", "cowbell",
                                               "bongo", "conga", "timbale", "agogo", "shaker", "wood", "clave", "triangle", "guiro", "whistle", "perc" };
    return o;
}
const std::map<int, std::pair<juce::String, int>>& gmDrum()
{
    static const std::map<int, std::pair<juce::String, int>> d {
        { 35, { "kick", 0 } }, { 36, { "kick", 0 } }, { 37, { "rim", 0 } }, { 38, { "snare", 0 } }, { 40, { "snare", 0 } }, { 39, { "clap", 0 } }, { 42, { "hat", 0 } },
        { 44, { "hat", 0 } }, { 46, { "openhat", 0 } }, { 41, { "tom", -7 } }, { 43, { "tom", -5 } }, { 45, { "tom", -3 } }, { 47, { "tom", 0 } }, { 48, { "tom", 2 } },
        { 50, { "tom", 5 } }, { 49, { "crash", 0 } }, { 52, { "crash", 0 } }, { 55, { "crash", 0 } }, { 57, { "crash", 0 } }, { 51, { "ride", 0 } }, { 59, { "ride", 0 } },
        { 53, { "bell", 0 } }, { 54, { "tamb", 0 } }, { 56, { "cowbell", 0 } }, { 58, { "perc", 4 } }, { 60, { "bongo", 0 } }, { 61, { "bongo", -5 } },
        { 62, { "conga", 2 } }, { 63, { "conga", 0 } }, { 64, { "conga", -5 } }, { 65, { "timbale", 0 } }, { 66, { "timbale", -5 } }, { 67, { "agogo", 0 } },
        { 68, { "agogo", -5 } }, { 69, { "shaker", 0 } }, { 70, { "shaker", 0 } }, { 82, { "shaker", 0 } }, { 71, { "whistle", 0 } }, { 72, { "whistle", 0 } },
        { 73, { "guiro", 0 } }, { 74, { "guiro", 0 } }, { 75, { "clave", 0 } }, { 76, { "wood", 0 } }, { 77, { "wood", -5 } }, { 78, { "perc", 7 } },
        { 79, { "perc", 3 } }, { 80, { "triangle", 0 } }, { 81, { "triangle", 0 } } };
    return d;
}
std::pair<juce::String, int> pieceOf (int key)
{
    if (auto it = gmDrum().find (key); it != gmDrum().end())
        return it->second;
    return { "perc", std::clamp (key - 60, -12, 12) };
}
struct Hint
{
    std::regex re;
    juce::String what;
};
const std::vector<Hint>& hints()
{
    const auto I = std::regex::ECMAScript | std::regex::icase;
    static const std::vector<Hint> h {
        { std::regex (R"(\b808s?\b)", I), "808s" }, { std::regex (R"(kick|\bbd\b|bass ?drum)", I), "p:kick" }, { std::regex (R"(snare|\bsnr\b|\bsd\b)", I), "p:snare" },
        { std::regex (R"(clap)", I), "p:clap" }, { std::regex (R"(\brim|snap|side ?stick)", I), "p:rim" }, { std::regex (R"(open ?h(i|at)|\boh\b)", I), "p:openhat" },
        { std::regex (R"(h(i|igh)[ -]?hats?|\bhh\b|\bhats?\b)", I), "p:hat" }, { std::regex (R"(crash|cymbal)", I), "p:crash" }, { std::regex (R"(\bride\b)", I), "p:ride" },
        { std::regex (R"(\btoms?\b)", I), "p:tom" }, { std::regex (R"(shaker|maraca)", I), "p:shaker" }, { std::regex (R"(tamb)", I), "p:tamb" },
        { std::regex (R"(cowbell)", I), "p:cowbell" }, { std::regex (R"(conga)", I), "p:conga" }, { std::regex (R"(bongo)", I), "p:bongo" },
        { std::regex (R"(\bperc)", I), "p:perc" }, { std::regex (R"(drum|\bkit\b|\bdrums?\b|\bbeat\b)", I), "drums" }, { std::regex (R"(\bsub\b|bass)", I), "Bass" },
        { std::regex (R"(\bpad|atmos|ambien|drone|texture)", I), "Pads" }, { std::regex (R"(choir|\bvox\b|vocal|voice)", I), "Vox" },
        { std::regex (R"(piano|\bkeys?\b|rhodes|\bep\b|organ|wurli|clav)", I), "Keys" }, { std::regex (R"(pluck|guitar|harp|kalimba|koto|sitar|banjo)", I), "Plucks" },
        { std::regex (R"(bell|mallet|marimba|vibe|glock|xylo|celest|music ?box)", I), "Mallets & Bells" },
        { std::regex (R"(string|violin|viola|cello|orch|brass|horn|trumpet|trombone|tuba|flute|\bsax|clarinet|oboe)", I), "Strings & Brass" },
        { std::regex (R"(chord|stab)", I), "Keys" }, { std::regex (R"(lead|synth|hook|\barp|melod)", I), "Leads" }, { std::regex (R"(\bfx\b|riser|sweep|impact|noise)", I), "FX" } };
    return h;
}
const Hint* findHint (const juce::String& s)
{
    const auto str = s.toStdString();
    for (auto& h : hints())
        if (std::regex_search (str, h.re))
            return &h;
    return nullptr;
}
struct GmRange
{
    int a, b;
    const char* cat;
    const char* words;
};
const std::vector<GmRange>& gmMap()
{
    static const std::vector<GmRange> g {
        { 0, 1, "Keys", "bright piano" }, { 2, 2, "Keys", "electric grand" }, { 3, 3, "Keys", "bright piano" }, { 4, 4, "Keys", "tine piano" }, { 5, 5, "Keys", "digital piano" },
        { 6, 6, "Keys", "harpsi" }, { 7, 7, "Keys", "clav" }, { 8, 8, "Mallets & Bells", "celesta" }, { 9, 9, "Mallets & Bells", "glockenspiel" },
        { 10, 10, "Mallets & Bells", "music box" }, { 11, 11, "Mallets & Bells", "vibraphone" }, { 12, 12, "Mallets & Bells", "marimba" },
        { 13, 13, "Mallets & Bells", "xylophone" }, { 14, 14, "Mallets & Bells", "tubular bell" }, { 15, 15, "Plucks", "koto" }, { 16, 16, "Keys", "drawbar organ" },
        { 17, 17, "Keys", "jazz organ" }, { 18, 18, "Keys", "rock organ" }, { 19, 19, "Keys", "church organ" }, { 20, 20, "Keys", "harmonium" },
        { 21, 23, "Keys", "accordion" }, { 24, 24, "Plucks", "nylon guitar" }, { 25, 25, "Plucks", "steel guitar" }, { 26, 27, "Plucks", "clean guitar" },
        { 28, 28, "Plucks", "muted guitar" }, { 29, 31, "Plucks", "crunch guitar" }, { 32, 32, "Bass", "upright" }, { 33, 33, "Bass", "finger" },
        { 34, 34, "Bass", "muted pick" }, { 35, 35, "Bass", "mellow" }, { 36, 37, "Bass", "slap" }, { 38, 39, "Bass", "synth saw" },
        { 40, 41, "Strings & Brass", "solo string" }, { 42, 43, "Strings & Brass", "low solo string" }, { 44, 44, "Strings & Brass", "tremolo" },
        { 45, 45, "Strings & Brass", "pizzicato" }, { 46, 46, "Plucks", "harp" }, { 47, 47, "Toms", "timpani" }, { 48, 49, "Strings & Brass", "strings ensemble" },
        { 50, 51, "Pads", "string pad" }, { 52, 53, "Vox", "vox ah" }, { 54, 54, "Vox", "synth choir" }, { 55, 55, "Strings & Brass", "orchestra hit" },
        { 56, 59, "Strings & Brass", "bright horn" }, { 60, 60, "Strings & Brass", "soft horn" }, { 61, 63, "Strings & Brass", "brass section" },
        { 64, 71, "Strings & Brass", "reed wind" }, { 72, 74, "Strings & Brass", "flute" }, { 75, 75, "Strings & Brass", "pan flute" },
        { 76, 78, "Strings & Brass", "flute" }, { 79, 79, "Strings & Brass", "ocarina" }, { 80, 80, "Leads", "square" }, { 81, 81, "Leads", "saw" },
        { 82, 82, "Leads", "flute" }, { 83, 83, "Leads", "soft sine" }, { 84, 84, "Leads", "screamer" }, { 85, 85, "Leads", "talk" }, { 86, 86, "Leads", "supersaw" },
        { 87, 87, "Leads", "fat" }, { 88, 88, "Pads", "dream" }, { 89, 89, "Pads", "warm" }, { 90, 90, "Pads", "supersaw" }, { 91, 91, "Pads", "choir" },
        { 92, 92, "Pads", "string" }, { 93, 93, "Pads", "glass" }, { 94, 94, "Pads", "airy" }, { 95, 95, "Pads", "sweep" }, { 96, 103, "Pads", "ambient" },
        { 104, 107, "Plucks", "koto" }, { 108, 108, "Mallets & Bells", "kalimba" }, { 109, 109, "Strings & Brass", "reed wind" },
        { 110, 110, "Strings & Brass", "solo string" }, { 111, 111, "Strings & Brass", "reed wind" }, { 112, 112, "Mallets & Bells", "tiny bell" },
        { 113, 113, "Percussion", "agogo" }, { 114, 114, "Mallets & Bells", "steel pan" }, { 115, 115, "Percussion", "woodblock" }, { 116, 116, "Toms", "taiko" },
        { 117, 117, "Toms", "mid" }, { 118, 118, "Toms", "synth" }, { 119, 119, "FX", "reverse crash" }, { 120, 127, "FX", "fx" } };
    return g;
}
bool drumCat (const juce::String& c)
{
    static const juce::StringArray d { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Cymbals", "Toms", "Percussion" };
    return d.contains (c);
}
bool isDrum (const juce::var& ch, const model::SoundCatalog& sounds)
{
    const auto type = js::get (ch, "type").toString();
    const auto* s = sounds.find (type);
    return type != "vocal" && s != nullptr && drumCat (s->cat);
}
// the closest built-in sound in a category to some words
juce::String soundIn (const juce::String& cat, const juce::String& words, const model::SoundCatalog& sounds)
{
    const auto ids = sounds.inCategory (cat);
    for (auto* s : ids)
        if (model::SoundCatalog::norm (s->name) == model::SoundCatalog::norm (words))
            return s->id;
    for (auto* s : sounds.search (cat + ": " + words, 30, model::SoundNature::synthetic)) // (as the web app picks)
        if (s->cat == cat)
            return s->id;
    return ids.empty() ? juce::String() : ids.front()->id;
}
juce::String pieceSound (const juce::String& pc, const model::SoundCatalog& sounds)
{
    const auto& P = pieces().at (pc);
    return soundIn (P.cat, P.snd, sounds);
}
int median (std::vector<int> a)
{
    if (a.empty())
        return 60;
    std::sort (a.begin(), a.end());
    return a[a.size() >> 1];
}
double stepTOf (const File& m, double bpm) { return m.ppq > 0 ? m.ppq / 4.0 : m.tps / ((m.tempo.value_or (bpm > 0 ? bpm : 120)) / 60 * 4); }
juce::String soundFor (const Part& pt, const juce::String& cat, const model::SoundCatalog& sounds)
{
    if (pt.set)
        for (auto& g : gmMap())
            if (pt.prog >= g.a && pt.prog <= g.b && cat == g.cat)
                return soundIn (cat, g.words, sounds);
    static const std::map<juce::String, juce::String> fixed { { "808s", "classic 808" }, { "Leads", "saw lead" }, { "Plucks", "synth pluck" }, { "Pads", "warm pad" },
                                                              { "Strings & Brass", "strings ensemble" }, { "Vox", "vox ah" }, { "Mallets & Bells", "marimba" }, { "FX", "impact" } };
    juce::String w;
    if (cat == "Keys")
        w = pt.poly >= 1.6 ? "tine piano" : "bright piano";
    else if (cat == "Bass")
        w = pt.avgLen >= 3 ? "finger" : "pluck bass";
    else if (auto it = fixed.find (cat); it != fixed.end())
        w = it->second;
    return soundIn (cat, w, sounds);
}
int fitKey (int p)
{
    while (p < 24)
        p += 12;
    while (p > 96)
        p -= 12;
    return p;
}
double bendOf (const Note& n) { return std::abs (n.b1 - n.b0) >= .5 ? jsRound ((n.b1 - n.b0) * 2) / 2 : 0; }
juce::var mineCh (const juce::var& S, const juce::String& cat, const juce::Array<juce::var>& notIn, const model::SoundCatalog& sounds)
{
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
        {
            const auto type = js::get (c, "type").toString();
            const auto* s = sounds.find (type);
            if (! notIn.contains (c) && type != "vocal" && type != "sampler" && s != nullptr && s->cat == cat)
                return c;
        }
    return {};
}
} // namespace

bool isMidiFile (const juce::File& f) { return f.hasFileExtension ("mid;midi;kar;rmi;smf"); }

juce::Result parse (const juce::MemoryBlock& data, File& m)
{
    m = {};
    const auto* u = static_cast<const uint8_t*> (data.getData());
    const size_t N = data.getSize();
    size_t p = 0;
    struct Short {};
    const auto need = [&] (size_t n) { if (p + n > N) throw Short {}; };
    const auto u32 = [&] { need (4); const uint32_t v = (uint32_t (u[p]) << 24) | (uint32_t (u[p + 1]) << 16) | (uint32_t (u[p + 2]) << 8) | u[p + 3]; p += 4; return v; };
    const auto u16 = [&] { need (2); const int v = (u[p] << 8) | u[p + 1]; p += 2; return v; };
    const auto vlq = [&]
    {
        double v = 0;
        int b = 0, k = 0;
        do
        {
            need (1);
            b = u[p++];
            v = v * 128 + (b & 127);
        } while ((b & 128) != 0 && ++k < 4);
        return v;
    };
    // the header: at the start, inside a RIFF RMID wrapper, or after a little junk
    long at = -1;
    for (size_t i = 0; i + 4 <= std::min<size_t> (N, 1028); ++i)
        if (u[i] == 0x4d && u[i + 1] == 0x54 && u[i + 2] == 0x68 && u[i + 3] == 0x64)
        {
            at = static_cast<long> (i);
            break;
        }
    if (at < 0)
        return juce::Result::fail ("it isn't a Standard MIDI File (the MThd header is missing)");
    struct Ev
    {
        double tick;
        int meta = -1; // meta type, or -1 for a channel message
        size_t data = 0, len = 0;
        int ty = 0, ch = 0, a = 0, b = 0, tr = 0, o = 0;
    };
    std::vector<std::vector<Ev>> tracks;
    try
    {
        p = static_cast<size_t> (at) + 4;
        const auto hl = u32();
        m.format = u16();
        u16();
        const int div = u16();
        p += hl > 6 ? hl - 6 : 0;
        if ((div & 0x8000) != 0)
        {
            double fps = 256 - (div >> 8);
            if (fps == 29)
                fps = 29.97;
            m.tps = fps * (div & 255);
            if (m.tps == 0)
                m.tps = 1000;
        }
        else
            m.ppq = div != 0 ? div : 96;
        while (p + 8 <= N && tracks.size() < 1024)
        {
            const juce::String id (reinterpret_cast<const char*> (u + p), 4);
            p += 4;
            const auto len = u32();
            const size_t end = std::min<size_t> (N, p + len);
            if (id != "MTrk")
            {
                p = end;
                continue;
            }
            std::vector<Ev> ev;
            double tick = 0;
            int rs = 0;
            try
            {
                while (p < end)
                {
                    tick += vlq();
                    need (1);
                    int st = u[p];
                    if ((st & 0x80) != 0)
                        ++p;
                    else if (rs != 0)
                        st = rs;
                    else
                        throw Short {};
                    if (st == 0xff)
                    {
                        need (1);
                        const int type = u[p++];
                        const auto l = static_cast<size_t> (vlq());
                        need (l);
                        Ev e { tick };
                        e.meta = type;
                        e.data = p;
                        e.len = l;
                        ev.push_back (e);
                        p += l;
                        if (type == 0x2f)
                            break;
                    }
                    else if (st == 0xf0 || st == 0xf7)
                    {
                        const auto l = static_cast<size_t> (vlq());
                        need (l);
                        p += l;
                        rs = 0;
                    }
                    else if (st >= 0xf1)
                        p += st == 0xf2 ? 2 : (st == 0xf1 || st == 0xf3) ? 1 : 0;
                    else
                    {
                        rs = st;
                        const int ty = st >> 4;
                        need (1);
                        const int a = u[p++] & 127;
                        int b = 0;
                        if (ty != 0xc && ty != 0xd)
                        {
                            need (1);
                            b = u[p++] & 127;
                        }
                        Ev e { tick };
                        e.ty = ty;
                        e.ch = st & 15;
                        e.a = a;
                        e.b = b;
                        ev.push_back (e);
                    }
                }
            }
            catch (Short) {} // a damaged track keeps what was read
            p = end;
            tracks.push_back (std::move (ev));
        }
    }
    catch (Short)
    {
        return juce::Result::fail ("the file ends too early");
    }
    if (tracks.empty())
        return juce::Result::fail ("the file has no tracks");
    m.tracks = static_cast<int> (tracks.size());
    // format 2 holds independent sequences: they play one after another
    if (m.format == 2)
    {
        double off = 0;
        for (auto& ev : tracks)
        {
            double mx = 0;
            for (auto& e : ev)
            {
                e.tick += off;
                mx = std::max (mx, e.tick);
            }
            off = mx;
        }
    }
    std::vector<Ev> all;
    for (size_t tr = 0; tr < tracks.size(); ++tr)
        for (size_t o = 0; o < tracks[tr].size(); ++o)
        {
            auto e = tracks[tr][o];
            e.tr = static_cast<int> (tr);
            e.o = static_cast<int> (o);
            all.push_back (e);
        }
    std::stable_sort (all.begin(), all.end(), [] (const Ev& x, const Ev& y) { return x.tick != y.tick ? x.tick < y.tick : x.tr != y.tr ? x.tr < y.tr : x.o < y.o; });

    // play the events through: programs, the sustain pedal and pitch bend per channel; note-ons paired with note-offs
    struct Ch { int prog = 0; bool set = false; double bend = 0, range = 2; int rpnM = 127, rpnL = 127; };
    std::array<Ch, 16> chs;
    std::map<int, std::vector<Note>> open; // insertion order matters for all-notes-off: kept by key
    std::vector<int> openOrder;
    struct Pedal { bool on = false; std::vector<Note> held; };
    std::map<int, Pedal> pedal;
    std::array<std::vector<std::pair<double, double>>, 16> bends;
    double lastUs = 0, last = 0;
    const auto finish = [&m] (Note n, double tick)
    {
        n.t1 = std::max (tick, n.t0 + 1);
        m.notes.push_back (n);
    };
    for (auto& e : all)
    {
        last = std::max (last, e.tick);
        if (e.meta >= 0)
        {
            const auto* d = u + e.data;
            if (e.meta == 0x51 && e.len >= 3)
            {
                const double us = (d[0] << 16) | (d[1] << 8) | d[2];
                if (us != 0 && us != lastUs)
                {
                    if (! m.tempo)
                        m.tempo = 60e6 / us;
                    ++m.tempoN;
                    lastUs = us;
                }
            }
            else if (e.meta == 0x58 && e.len >= 2 && ! m.sig)
                m.sig = std::make_pair (d[0] != 0 ? d[0] : 4, static_cast<int> (std::pow (2, std::min (6, static_cast<int> (d[1])))));
            else if (e.meta == 0x59 && e.len >= 2 && ! m.key)
                m.key = std::make_pair (static_cast<int> (static_cast<int8_t> (d[0])), d[1] != 0 ? 1 : 0);
            else if (e.meta == 3 && m.names.count (e.tr) == 0)
                m.names[e.tr] = text (d, e.len);
            else if (e.meta == 4 && m.insts.count (e.tr) == 0)
                m.insts[e.tr] = text (d, e.len);
            continue;
        }
        auto& c = chs[static_cast<size_t> (e.ch)];
        const int pk = e.tr * 16 + e.ch;
        if (e.ty == 9 && e.b > 0)
        {
            const int k = pk * 128 + e.a;
            if (open.count (k) == 0)
                openOrder.push_back (k);
            Note n;
            n.t0 = e.tick;
            n.key = e.a;
            n.vel = e.b;
            n.ch = e.ch;
            n.tr = e.tr;
            n.prog = c.prog;
            n.set = c.set;
            open[k].push_back (n);
        }
        else if (e.ty == 8 || e.ty == 9)
        {
            auto it = open.find (pk * 128 + e.a);
            if (it != open.end() && ! it->second.empty())
            {
                const auto n = it->second.front();
                it->second.erase (it->second.begin());
                auto ps = pedal.find (pk);
                if (ps != pedal.end() && ps->second.on)
                    ps->second.held.push_back (n);
                else
                    finish (n, e.tick);
            }
        }
        else if (e.ty == 0xb)
        {
            if (e.a == 64)
            {
                auto& s = pedal[pk];
                const bool on = e.b >= 64;
                if (s.on && ! on)
                {
                    for (auto& n : s.held)
                        finish (n, e.tick);
                    s.held.clear();
                }
                s.on = on;
            }
            else if (e.a == 101)
                c.rpnM = e.b;
            else if (e.a == 100)
                c.rpnL = e.b;
            else if (e.a == 6 && c.rpnM == 0 && c.rpnL == 0)
                c.range = e.b != 0 ? e.b : 2;
            else if (e.a == 121)
            {
                c.bend = 0;
                bends[static_cast<size_t> (e.ch)].emplace_back (e.tick, 0);
            }
            else if (e.a == 120 || e.a == 123)
            {
                for (auto k : openOrder)
                    if (k / 128 == pk)
                        if (auto it = open.find (k); it != open.end())
                        {
                            for (auto& n : it->second)
                                finish (n, e.tick);
                            open.erase (it);
                        }
                openOrder.erase (std::remove_if (openOrder.begin(), openOrder.end(), [&open] (int k) { return open.count (k) == 0; }), openOrder.end());
                if (auto ps = pedal.find (pk); ps != pedal.end())
                {
                    for (auto& n : ps->second.held)
                        finish (n, e.tick);
                    ps->second.held.clear();
                }
            }
        }
        else if (e.ty == 0xc)
        {
            c.prog = e.a;
            c.set = true;
        }
        else if (e.ty == 0xe)
        {
            c.bend = (((e.b << 7) | e.a) - 8192) / 8192.0 * c.range;
            bends[static_cast<size_t> (e.ch)].emplace_back (e.tick, c.bend);
        }
    }
    for (auto k : openOrder)
        if (auto it = open.find (k); it != open.end())
            for (auto& n : it->second)
                finish (n, last);
    for (auto& [k, s] : pedal)
        for (auto& n : s.held)
            finish (n, last);
    std::stable_sort (m.notes.begin(), m.notes.end(), [] (const Note& x, const Note& y) { return x.t0 != y.t0 ? x.t0 < y.t0 : x.key < y.key; });
    // pitch bend: the bend a note starts on, and how far it has moved by its end (a slide)
    const auto bendAt = [&bends] (int ch, double t)
    {
        const auto& b = bends[static_cast<size_t> (ch)];
        long lo = 0, hi = static_cast<long> (b.size()) - 1;
        double v = 0;
        while (lo <= hi)
        {
            const long mid = (lo + hi) >> 1;
            if (b[static_cast<size_t> (mid)].first <= t)
            {
                v = b[static_cast<size_t> (mid)].second;
                lo = mid + 1;
            }
            else
                hi = mid - 1;
        }
        return v;
    };
    for (auto& n : m.notes)
    {
        n.b0 = bendAt (n.ch, n.t0);
        n.b1 = bendAt (n.ch, n.t1 - 1);
    }
    double lenT = 0;
    for (auto& n : m.notes)
        lenT = std::max (lenT, n.t1);
    m.lenT = lenT > 0 ? lenT : last;
    return juce::Result::ok();
}

int barsOf (const File& m, double bpm) { return std::max (1, static_cast<int> (std::ceil (m.lenT / stepTOf (m, bpm) / 16 - 1e-6))); }

juce::String keyName (std::pair<int, int> k)
{
    static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int maj = ((k.first * 7) % 12 + 12) % 12, pc = k.second != 0 ? (maj + 9) % 12 : maj;
    return juce::String (nn[pc]) + (k.second != 0 ? " minor" : " major");
}

std::vector<Part> partsOf (const File& m, double bpm)
{
    std::map<int, std::vector<Note>> by;
    for (auto& n : m.notes)
        by[n.tr * 16 + n.ch].push_back (n);
    std::map<int, int> multi;
    for (auto& [k, ns] : by)
        ++multi[k / 16];
    const double stepT = stepTOf (m, bpm);
    std::vector<Part> out;
    int i = 0;
    static const std::regex generic (R"(^(track|untitled|midi|seq)\s*\d*$)", std::regex::ECMAScript | std::regex::icase);
    for (auto& [k, ns] : by)
    {
        Part pt;
        pt.i = i++;
        pt.tr = k / 16;
        pt.ch = k % 16;
        pt.notes = ns;
        pt.drum = pt.ch == 9;
        std::vector<int> progs, keys;
        for (auto& n : ns)
        {
            pt.set = pt.set || n.set;
            progs.push_back (n.prog);
            keys.push_back (n.key);
        }
        pt.prog = median (progs);
        const auto nm = m.names.count (pt.tr) != 0 ? m.names.at (pt.tr).trim() : juce::String();
        const auto inst = m.insts.count (pt.tr) != 0 ? m.insts.at (pt.tr).trim() : juce::String();
        juce::String label = nm.isNotEmpty() && ! std::regex_search (nm.toStdString(), generic) ? nm
                           : inst.isNotEmpty()                                                   ? inst
                           : pt.drum                                                             ? juce::String ("Drums")
                           : pt.set                                                              ? juce::String (gmNames[pt.prog])
                                                                                                 : "Track " + juce::String (pt.tr + 1);
        if (multi[pt.tr] > 1 && nm.isNotEmpty())
            label = pt.drum ? juce::String ("Drums") : pt.set ? juce::String (gmNames[pt.prog]) : nm + " (ch " + juce::String (pt.ch + 1) + ")";
        // how many notes sound at once, on average (chords or a single line)
        double poly = 0;
        const size_t K = std::min<size_t> (ns.size(), 400);
        for (size_t j = 0; j < K; ++j)
        {
            const double a = ns[static_cast<size_t> (std::floor (static_cast<double> (j) * ns.size() / K))].t0;
            int c = 0;
            for (auto& n : ns)
                c += (n.t0 <= a && n.t1 > a) ? 1 : 0;
            poly += c;
        }
        pt.poly = poly / std::max<size_t> (1, K);
        double sumLen = 0;
        for (auto& n : ns)
            sumLen += n.t1 - n.t0;
        pt.avgLen = sumLen / ns.size() / stepT;
        pt.label = label.substring (0, 40);
        pt.inst = pt.drum ? juce::String ("Drum kit") : pt.set ? juce::String (gmNames[pt.prog]) : juce::String ("No instrument set");
        pt.lo = 127;
        pt.hi = 0;
        for (auto kk : keys)
        {
            pt.lo = std::min (pt.lo, kk);
            pt.hi = std::max (pt.hi, kk);
        }
        pt.med = median (keys);
        out.push_back (std::move (pt));
    }
    return out;
}

juce::String guess (const Part& pt)
{
    const auto words = pt.label + " " + (pt.drum ? juce::String() : pt.inst);
    if (pt.drum)
    {
        const auto* h = findHint (pt.label);
        std::set<juce::String> ps;
        for (auto& n : pt.notes)
            ps.insert (pieceOf (n.key).first);
        return h != nullptr && h->what.startsWith ("p:") && ps.size() == 1 ? h->what : juce::String ("kit");
    }
    const Hint* h = findHint (pt.label);
    if (h == nullptr && ! pt.set)
        h = findHint (words);
    if (h != nullptr)
    {
        if (h->what == "drums")
        {
            bool all = true;
            for (auto& n : pt.notes)
                all = all && gmDrum().count (n.key) != 0;
            return all ? "kit" : "p:perc";
        }
        return h->what.startsWith ("p:") ? h->what : "c:" + h->what;
    }
    if (pt.set)
        for (auto& g : gmMap())
            if (pt.prog >= g.a && pt.prog <= g.b)
                return juce::String ("c:") + g.cat;
    if (pt.med < 48 && pt.poly < 1.3)
        return "c:Bass";
    if (pt.poly >= 1.6)
        return "c:Keys";
    return pt.avgLen < 1.5 ? "c:Plucks" : "c:Leads";
}

juce::String destLabel (const Part& pt, const juce::String& d, const juce::var& S)
{
    const auto& sounds = model::SoundCatalog::builtIn();
    if (d == "kit")
    {
        juce::StringArray ps;
        for (auto& n : pt.notes)
            ps.addIfNotAlreadyThere (pieceOf (n.key).first);
        juce::StringArray labels;
        for (int i = 0; i < std::min (5, ps.size()); ++i)
            labels.add (pieces().at (ps[i]).label);
        return juce::String (ps.size()) + " drum channel" + (ps.size() == 1 ? "" : "s") + ": " + labels.joinIntoString (", ") + (ps.size() > 5 ? "..." : "");
    }
    if (d == "kitmine")
        return "your drum channels where they match, new ones for the rest";
    if (d.startsWith ("p:"))
        if (const auto* s = sounds.find (pieceSound (d.substring (2), sounds)))
            return s->name;
    if (d.startsWith ("c:"))
        if (const auto* s = sounds.find (soundFor (pt, d.substring (2), sounds)))
            return s->name;
    if (d.startsWith ("ch:"))
        return "its notes go onto this channel";
    juce::ignoreUnused (S);
    return {};
}

std::vector<std::pair<juce::String, juce::String>> destOptions (const Part& pt, const juce::var& S)
{
    std::vector<std::pair<juce::String, juce::String>> o;
    bool allDrum = true;
    for (auto& n : pt.notes)
        allDrum = allDrum && gmDrum().count (n.key) != 0;
    if (pt.drum || allDrum)
    {
        o.emplace_back ("kit", "Drum kit, a channel per drum" /* midi.js: "split into kick, snare, hats..." (too long for the box) */);
        o.emplace_back ("kitmine", "Drum kit, onto my drum channels");
    }
    if (pt.drum)
        for (auto& k : pieceOrder())
            o.emplace_back ("p:" + k, juce::String ("One drum: ") + pieces().at (k).label);
    for (auto& c : model::SoundCatalog::builtIn().categories())
        o.emplace_back ("c:" + c.name, (drumCat (c.name) ? "Sound: " : "Instrument: ") + c.name);
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() != "vocal")
                o.emplace_back ("ch:" + js::get (c, "id").toString(), "Into my channel: " + js::get (c, "name").toString());
    return o;
}

Result import (juce::var& S, const File& m, const std::vector<Part>& parts, const Options& o, const model::SoundCatalog& sounds)
{
    Result out;
    std::vector<const Part*> use;
    for (auto& pt : parts)
        if (pt.use)
            use.push_back (&pt);
    if (use.empty())
    {
        out.err = "Pick at least one part to import";
        return out;
    }
    const double bpm = js::toNumber (S, "bpm");
    const double stepT = stepTOf (m, bpm);
    // positions in steps (16ths), shifted past empty bars at the start, rounded to the grid or an eighth of a step
    double first = std::numeric_limits<double>::infinity();
    for (auto* pt : use)
        for (auto& n : pt->notes)
            first = std::min (first, n.t0 / stepT);
    const double shift = o.trim && std::isfinite (first) ? std::floor (first / 16 + 1e-6) * 16 : 0, q = o.quant;
    const auto pos = [&] (const Note& n)
    {
        double s = n.t0 / stepT - shift, e = n.t1 / stepT - shift;
        if (q > 0)
        {
            s = jsRound (s / q) * q;
            e = std::max (s + q, jsRound (e / q) * q);
        }
        else
        {
            s = q8 (s);
            e = std::max (s + .125, q8 (e));
        }
        return std::make_pair (std::max (0.0, s), e - std::max (0.0, s));
    };
    const auto vel = [] (const Note& n) { return std::max (.05, jsRound (n.vel / 127.0 * 100) / 100); };
    const auto target = o.mode == "channel" ? model::chan (S, o.ch) : juce::var();
    if (o.mode == "channel" && (! js::truthy (target) || js::get (target, "type").toString() == "vocal"))
    {
        out.err = "Pick an instrument channel in the piano roll first";
        return out;
    }
    // channels: new ones, or ones already in the project; each collects hits (drums) or notes (everything else)
    struct Hit { double s, l, v; int p; double b = 0; };
    struct Chan
    {
        juce::var ch;
        std::vector<Hit> hits;
        bool drum = false, pitched = false, steps = false;
        juce::String group;
        std::optional<int> mid;
    };
    juce::Array<juce::var> made;
    std::vector<juce::String> order;
    std::map<juce::String, Chan> chans;
    const auto chanFor = [&] (const juce::String& key, const std::function<juce::var()>& mk, const juce::String& group, bool drum) -> Chan&
    {
        if (auto it = chans.find (key); it != chans.end())
            return it->second;
        order.push_back (key);
        auto& c = chans[key];
        c.ch = mk();
        c.drum = drum;
        c.group = group;
        return c;
    };
    const auto newCh = [&] (const juce::String& type, const juce::String& name)
    {
        auto c = model::mkCh (type, {}, sounds);
        if (name.isNotEmpty())
            js::set (c, "name", name.substring (0, 32));
        js::get (S, "channels").getArray()->add (c);
        made.add (c);
        return c;
    };
    const bool tDrum = js::truthy (target) && isDrum (target, sounds);
    juce::String tCat;
    if (tDrum)
        if (const auto* s = sounds.find (js::get (target, "type").toString()))
            tCat = s->cat;
    // drums onto one drum channel: just the drum that matches it (the kicks onto a kick), unless none does
    const auto tMatch = [&] (const Note& n) { return juce::String (pieces().at (pieceOf (n.key).first).cat) == tCat; };
    bool tPick = false;
    if (tDrum)
        for (auto* pt : use)
            if (pt->drum)
                for (auto& n : pt->notes)
                    tPick = tPick || tMatch (n);
    for (auto* pt : use)
    {
        const auto& d = pt->dest;
        const auto& gname = pt->label;
        for (auto& n : pt->notes)
        {
            const auto [s, l] = pos (n);
            if (js::truthy (target))
            {
                auto& c = chanFor ("t", [&] { return target; }, "x", false);
                if (! tDrum)
                    c.hits.push_back ({ s, l, vel (n), fitKey (n.key + static_cast<int> (jsRound (n.b0))), bendOf (n) });
                else if (pt->drum)
                {
                    if (tPick && ! tMatch (n))
                        continue;
                    const auto [pc, off] = pieceOf (n.key);
                    c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (target, sounds) + (pieces().at (pc).pitched && tPick ? off : 0) });
                }
                else
                    c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (target, sounds) + (pt->lo != pt->hi ? std::clamp (n.key - pt->med, -12, 12) : 0) });
                continue;
            }
            if (d == "kit" || d == "kitmine")
            {
                const auto [pc, off] = pieceOf (n.key);
                const auto& P = pieces().at (pc);
                auto& c = chanFor ("k:" + pc, [&]
                {
                    if (d == "kitmine")
                        if (auto ex = mineCh (S, P.cat, made, sounds); js::truthy (ex))
                            return ex;
                    return newCh (pieceSound (pc, sounds), P.label);
                }, "Drums", true);
                c.pitched = c.pitched || P.pitched;
                c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (c.ch, sounds) + (P.pitched ? off : 0) });
            }
            else if (d.startsWith ("p:"))
            {
                // one drum sound for the whole part; pitched drums keep the part's melody around their own pitch
                const auto pc = d.substring (2);
                const auto& P = pieces().at (pc);
                auto& c = chanFor ("p:" + juce::String (pt->i), [&] { return newCh (pieceSound (pc, sounds), pt->label.isNotEmpty() ? pt->label : juce::String (P.label)); }, gname, true);
                if (! c.mid)
                {
                    c.mid = pt->med;
                    c.pitched = P.pitched && pt->lo != pt->hi;
                }
                c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (c.ch, sounds) + (c.pitched ? std::clamp (n.key - *c.mid, -12, 12) : 0) });
            }
            else if (d.startsWith ("ch:"))
            {
                const auto ex = model::chan (S, d.substring (3));
                if (! js::truthy (ex))
                    continue;
                const bool dr = isDrum (ex, sounds);
                auto& c = chanFor ("x:" + js::get (ex, "id").toString(), [&] { return ex; }, gname, dr);
                if (dr)
                    c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (ex, sounds) });
                else
                    c.hits.push_back ({ s, l, vel (n), fitKey (n.key + static_cast<int> (jsRound (n.b0))), bendOf (n) });
            }
            else
            {
                const auto cat = d.substring (2);
                const bool dr = drumCat (cat);
                auto& c = chanFor ("c:" + juce::String (pt->i), [&] { return newCh (soundFor (*pt, cat, sounds), pt->label); }, gname, dr);
                // a drum sound plays the part around its own pitch; anything else plays the notes as written
                if (dr)
                {
                    if (! c.mid)
                    {
                        c.mid = pt->med;
                        c.pitched = pt->lo != pt->hi;
                    }
                    c.hits.push_back ({ s, std::min (l, 2.0), vel (n), model::rootOf (c.ch, sounds) + (c.pitched ? std::clamp (n.key - *c.mid, -12, 12) : 0) });
                }
                else
                    c.hits.push_back ({ s, l, vel (n), fitKey (n.key + static_cast<int> (jsRound (n.b0))), bendOf (n) });
            }
        }
    }
    // drum channels whose hits all sit on the 16th grid become steps; the rest stay notes (rolls, flams, swing)
    for (auto& key : order)
    {
        auto& c = chans[key];
        bool grid = c.drum && ! c.pitched;
        std::set<double> at;
        for (auto& h : c.hits)
        {
            grid = grid && std::abs (h.s - jsRound (h.s)) < .13;
            at.insert (jsRound (h.s));
        }
        c.steps = grid && at.size() == c.hits.size();
        if (c.steps)
            for (auto& h : c.hits)
                h.s = jsRound (h.s);
        std::stable_sort (c.hits.begin(), c.hits.end(), [] (const Hit& a, const Hit& b) { return a.s != b.s ? a.s < b.s : a.p < b.p; });
    }
    // how long it is: notes that ring on up to a beat past a bar line don't make the pattern a bar longer
    double total = 1;
    for (auto& key : order)
        for (auto& h : chans[key].hits)
            total = std::max (total, chans[key].steps ? h.s + 1 : std::max (h.s + .125, h.s + h.l - 4));
    const auto fill = [&] (juce::var& p, const Chan& c, const std::vector<Hit>& hits)
    {
        auto cell = model::cell (p, js::get (c.ch, "id").toString());
        const double plen = js::toNumber (p, "len");
        auto* steps = js::get (cell, "steps").getArray();
        auto notesVar = js::get (cell, "notes");
        if (! notesVar.isArray())
        {
            notesVar = juce::Array<juce::var>();
            js::set (cell, "notes", notesVar);
        }
        auto* notes = js::get (cell, "notes").getArray();
        for (auto& h : hits)
        {
            if (c.steps)
            {
                if (h.s < plen && steps != nullptr)
                {
                    const auto i = static_cast<int> (h.s);
                    steps->set (i, std::max (js::toNumber (steps->getReference (i)), h.v >= .97 ? 1.0 : h.v));
                }
            }
            else if (h.s < plen)
            {
                auto n = js::object();
                js::set (n, "p", h.p);
                js::set (n, "s", h.s);
                js::set (n, "l", std::max (.125, std::min (h.l, plen - h.s)));
                js::set (n, "v", h.v);
                if (h.b != 0)
                    js::set (n, "b", std::clamp (h.b, -12.0, 12.0));
                notes->add (n);
            }
        }
    };
    static const int LENS[] = { 16, 32, 64, 128, 256 };
    const auto lensFind = [] (double t) -> int
    {
        for (auto L : LENS)
            if (L >= t)
                return L;
        return 0;
    };
    out.channels = made.size();
    for (auto& key : order)
        out.notes += static_cast<int> (chans[key].hits.size());
    const auto finishUp = [&]
    {
        if (o.tempo && m.tempo)
        {
            const double b = std::clamp (jsRound (*m.tempo * 10) / 10, 40.0, 240.0);
            js::set (S, "bpm", b);
            out.bpm = b;
        }
        if (o.key && m.key)
        {
            const int maj = ((m.key->first * 7) % 12 + 12) % 12, pc = m.key->second != 0 ? (maj + 9) % 12 : maj;
            js::set (S, "key", pc);
            js::set (S, "scale", m.key->second != 0 ? "minor" : "major");
            out.key = keyName (*m.key);
        }
    };
    // into the piano roll's channel: the current pattern, made long enough (up to 16 bars)
    if (js::truthy (target))
    {
        auto p = model::curPat (S);
        const int need = lensFind (total) != 0 ? lensFind (total) : 256;
        if (js::toNumber (p, "len") < need)
        {
            js::set (p, "len", need);
            if (auto* data = js::get (p, "data").getDynamicObject())
                for (auto& prop : data->getProperties())
                    model::cell (p, prop.name.toString());
            out.grew = need;
        }
        auto cell = model::cell (p, js::get (target, "id").toString());
        if (o.replace)
        {
            js::set (cell, "notes", juce::Array<juce::var>());
            if (auto* st = js::get (cell, "steps").getArray())
                for (int i = 0; i < st->size(); ++i)
                    st->set (i, 0);
        }
        if (auto it = chans.find ("t"); it != chans.end())
        {
            it->second.steps = false;
            fill (p, it->second, it->second.hits);
        }
        out.cut = total > js::toNumber (p, "len");
        out.pattern = js::get (p, "name").toString();
        finishUp();
        return out;
    }
    // patterns: the whole file in one, or in sections of the same length (repeats share one), per part or all together
    const double L = o.len > 0 ? o.len : (total <= 256 ? lensFind (total) : 64);
    const int nSec = static_cast<int> (std::ceil (total / L));
    std::vector<std::pair<juce::String, std::vector<juce::String>>> groups; // (group name, channel keys)
    if (o.group == "parts")
    {
        for (auto& key : order)
        {
            const auto& g = chans[key].group;
            auto it = std::find_if (groups.begin(), groups.end(), [&g] (auto& x) { return x.first == g; });
            if (it == groups.end())
                groups.push_back ({ g, { key } });
            else
                it->second.push_back (key);
        }
    }
    else
        groups.push_back ({ {}, order });
    auto base = o.name.isNotEmpty() ? o.name : juce::String ("MIDI");
    if (base.lastIndexOfChar ('.') > 0)
        base = base.upToLastOccurrenceOf (".", false, false);
    base = base.replaceCharacter ('_', ' ').trim().substring (0, 30);
    while (base.contains ("  "))
        base = base.replace ("  ", " ");
    if (base.isEmpty())
        base = "MIDI";
    struct Arr { int gi, j; juce::var p; };
    std::vector<Arr> arr;
    for (size_t gi = 0; gi < groups.size(); ++gi)
    {
        const auto& [g, keys] = groups[gi];
        std::map<std::vector<double>, juce::var> seen;
        int letter = 0;
        for (int j = 0; j < nSec; ++j)
        {
            const double a = j * L, b = a + L;
            std::vector<std::pair<const Chan*, std::vector<Hit>>> part;
            for (auto& key : keys)
            {
                const auto& c = chans[key];
                // a note that reaches past the section's end carries on at the start of the next one
                std::vector<Hit> hs;
                for (auto& h : c.hits)
                {
                    if (h.s >= a && h.s < b)
                    {
                        auto x = h;
                        x.s = h.s - a;
                        x.l = std::min (h.l, b - h.s);
                        hs.push_back (x);
                    }
                    else if (! c.drum && h.s < a && h.s + h.l > a + .25)
                    {
                        auto x = h;
                        x.s = 0;
                        x.l = std::min (h.s + h.l, b) - a;
                        x.b = 0;
                        hs.push_back (x);
                    }
                }
                if (! hs.empty())
                    part.push_back ({ &c, std::move (hs) });
            }
            if (part.empty())
                continue;
            std::vector<double> sig;
            for (auto& [c, hs] : part)
            {
                sig.push_back (-1e9);
                sig.push_back (static_cast<double> (std::find (order.begin(), order.end(), [&] { for (auto& k : order) if (&chans[k] == c) return k; return juce::String(); }()) - order.begin()));
                for (auto& h : hs)
                    sig.insert (sig.end(), { h.s, h.l, static_cast<double> (h.p), h.v, h.b });
            }
            juce::var p;
            if (auto it = seen.find (sig); it != seen.end())
                p = it->second;
            else
            {
                const auto nm = g.isNotEmpty() ? base + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + g : base;
                juce::String pname = nm;
                if (nSec > 1)
                {
                    const int l0 = letter++;
                    pname = nm + " " + juce::String::charToString (static_cast<juce::juce_wchar> ('A' + l0 % 26)) + (letter > 26 ? juce::String ((letter + 25) / 26) : juce::String());
                }
                p = model::mkPat (pname.substring (0, 40), L);
                if (g.isNotEmpty())
                    js::set (p, "color", js::get (part[0].first->ch, "color"));
                for (auto& [c, hs] : part)
                    fill (p, *c, hs);
                js::get (S, "patterns").getArray()->add (p);
                seen[sig] = p;
                ++out.patterns;
            }
            arr.push_back ({ static_cast<int> (gi), j, p });
        }
    }
    if (arr.empty())
    {
        auto* chs = js::get (S, "channels").getArray();
        for (auto& c : made)
            chs->removeFirstMatchingValue (c);
        out.err = "Nothing in those parts to import";
        return out;
    }
    js::set (S, "cur", js::get (arr[0].p, "id"));
    // the playlist: one row per group, after the song (or where the file was dropped)
    if (o.place)
    {
        auto* clips = js::get (S, "clips").getArray();
        auto* tracks = js::get (S, "tracks").getArray();
        std::vector<juce::var> ok;
        double end = 0;
        for (auto& k : *clips)
            if (model::clipOk (S, k))
            {
                ok.push_back (k);
                end = std::max (end, js::toNumber (k, "s") + model::clipLen (S, k));
            }
        const double start = o.at ? o.at->first : std::ceil (end / 16) * 16;
        const auto used = [&] (int t) { for (auto& k : ok) if (static_cast<int> (js::toNumber (k, "t")) == t) return true; return false; };
        static const std::regex plainRe (R"(^Track \d+$)");
        const auto plain = [&] (int t) { return std::regex_search (js::get (tracks->getReference (t), "name").toString().toStdString(), plainRe); };
        const auto freeFrom = [&] (int t)
        {
            for (auto& k : ok)
                if (static_cast<int> (js::toNumber (k, "t")) == t && js::toNumber (k, "s") + model::clipLen (S, k) > start)
                    return false;
            return true;
        };
        std::vector<int> rows;
        for (size_t gi = 0; gi < groups.size(); ++gi)
        {
            const auto nm = (groups[gi].first.isNotEmpty() ? groups[gi].first : base).substring (0, 24);
            int t = -1;
            if (o.at)
                t = o.at->second + static_cast<int> (gi);
            else
                for (int i = 0; i < tracks->size() && t < 0; ++i)
                    if (std::find (rows.begin(), rows.end(), i) == rows.end() && model::SoundCatalog::norm (js::get (tracks->getReference (i), "name").toString()) == model::SoundCatalog::norm (nm) && freeFrom (i))
                        t = i;
            if (t < 0)
                for (int i = 0; i < tracks->size() && t < 0; ++i)
                    if (std::find (rows.begin(), rows.end(), i) == rows.end() && ! used (i) && plain (i))
                        t = i;
            if (t < 0)
                t = tracks->size();
            while (t >= tracks->size())
            {
                auto tk = js::object();
                js::set (tk, "name", "Track " + juce::String (tracks->size() + 1));
                js::set (tk, "mute", false);
                tracks->add (tk);
            }
            if (plain (t) && ! used (t))
                js::set (tracks->getReference (t), "name", nm);
            rows.push_back (t);
        }
        for (auto& x : arr)
        {
            auto k = js::object();
            js::set (k, "t", rows[static_cast<size_t> (x.gi)]);
            js::set (k, "s", start + x.j * L);
            js::set (k, "p", js::get (x.p, "id"));
            clips->add (k);
        }
        const double last = start + nSec * L;
        if (std::ceil (last / 16) + 2 > js::toNumber (S, "bars"))
            js::set (S, "bars", std::ceil (last / 16) + 2);
        js::set (S, "mode", "song");
        js::set (S, "start", std::floor (start / 16));
        out.placed = true;
        out.at = start / 16 + 1;
    }
    out.len = L;
    out.sections = nSec;
    out.bars = static_cast<int> (std::ceil (total / 16));
    if (! made.isEmpty())
    {
        js::set (S, "sel", js::get (made[0], "id"));
        out.firstNewChannel = js::get (made[0], "id").toString();
    }
    finishUp();
    return out;
}
Preview voicesOf (const Part& pt, const File& m, const juce::var& S, const juce::String& rollCh, const model::SoundCatalog& sounds)
{
    const double bpm = js::toNumber (S, "bpm");
    const double stepT = stepTOf (m, bpm), sec = 60 / (m.tempo.value_or (bpm > 0 ? bpm : 120)) / 4;
    const auto& d = pt.dest;
    double minT = 1e300;
    for (auto& n : pt.notes)
        minT = std::min (minT, n.t0);
    const double first = pt.notes.empty() ? 0 : std::floor (minT / stepT / 16) * 16, until = first + 64;
    Preview out;
    out.first = first;
    out.secs = 64 * sec;
    out.sec = sec;
    const auto rootT = [&] (const juce::String& type) { const auto* s = sounds.find (type); return s != nullptr ? s->root : 60; };
    const auto rel = [&] (const Note& n) { return pt.lo != pt.hi ? std::clamp (n.key - pt.med, -12, 12) : 0; };
    const auto add = [&] (const juce::String& type, const Note& n, double p, double b = 0)
    {
        if (type.isEmpty() || sounds.find (type) == nullptr)
            return;
        const double s0 = n.t0 / stepT;
        if (s0 >= until)
            return;
        auto it = std::find_if (out.voices.begin(), out.voices.end(), [&] (const PreviewVoice& v) { return v.type == type; });
        if (it == out.voices.end())
        {
            out.voices.push_back ({ type, {} });
            it = std::prev (out.voices.end());
        }
        if (it->notes.size() > 400)
            return;
        it->notes.push_back ({ (s0 - first) * sec, p, std::clamp ((n.t1 - n.t0) / stepT * sec, .05, 4.0), std::max (.05, n.vel / 127.0), b });
    };
    const auto onChannel = [&] (const juce::var& ex, const Note& n)
    {
        const auto type = js::get (ex, "type").toString();
        if (! js::truthy (ex) || sounds.find (type) == nullptr)
            return;
        const bool dr = isDrum (ex, sounds);
        add (type, n, dr ? model::rootOf (ex, sounds) : fitKey (n.key + static_cast<int> (jsRound (n.b0))), dr ? 0 : bendOf (n));
    };
    for (auto& n : pt.notes)
    {
        if (d == "kit" || d == "kitmine")
        {
            const auto [pc, off] = pieceOf (n.key);
            const auto& P = pieces().at (pc);
            const auto ex = d == "kitmine" ? mineCh (S, P.cat, {}, sounds) : juce::var();
            const auto type = js::truthy (ex) ? js::get (ex, "type").toString() : pieceSound (pc, sounds);
            add (type, n, rootT (type) + (P.pitched ? off : 0));
        }
        else if (d.startsWith ("p:"))
        {
            const auto pc = d.substring (2);
            const auto type = pieceSound (pc, sounds);
            add (type, n, rootT (type) + (pieces().at (pc).pitched ? rel (n) : 0));
        }
        else if (d.startsWith ("c:"))
        {
            const auto cat = d.substring (2);
            const auto type = soundFor (pt, cat, sounds);
            const bool dr = drumCat (cat);
            add (type, n, dr ? rootT (type) + rel (n) : fitKey (n.key + static_cast<int> (jsRound (n.b0))), dr ? 0 : bendOf (n));
        }
        else if (d.startsWith ("ch:"))
            onChannel (model::chan (S, d.substring (3)), n);
        else if (d == "roll")
            onChannel (model::chan (S, rollCh), n);
    }
    return out;
}
} // namespace bb::midi
