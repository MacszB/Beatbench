#pragma once

#include "model/JsValue.h"
#include "model/SoundCatalog.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Glide (native only): a channel that plays one note at a time, each sliding from the one before it when they touch
// or overlap, as a mono synth with portamento does. The channel's settings:
//   glide       0..1, 0 or missing: off (the knob; glideSeconds() is what it means)
//   glideLeg    connected notes carry on one sound (true) or each starts it anew (false); missing: what suits the sound
//   glideAlways also slides between notes with a gap between them
namespace bb::model
{
inline double glideSeconds (double knob) { return juce::jlimit (0.0, 1.0, knob) * juce::jlimit (0.0, 1.0, knob); }
// A slide in the room there is until the pitch goes elsewhere: it always lands on its note, and the note is heard for a
// moment. (With a slow glide and short notes the pitch never got to any of them: a melody out of tune.)
inline double glideWithin (double wanted, double room) { return std::min (wanted, std::max (0.0, room) * .75); }
inline double glideKnob (double seconds) { return std::sqrt (juce::jlimit (0.0, 1.0, seconds)); }

// Whether a channel can glide at all: melodic sounds, and samplers that aren't chopped into slices.
inline bool canGlide (const juce::var& ch, const SoundCatalog& sounds = SoundCatalog::builtIn())
{
    const auto type = js::get (ch, "type").toString();
    if (type == "sampler")
        return ! js::truthy (js::get (js::get (js::get (ch, "smp"), "sl"), "on")); // (a chopped sample's notes pick slices)
    const auto* s = sounds.find (type);
    return s != nullptr && s->kind == "synth";
}

inline double glideOf (const juce::var& ch, const SoundCatalog& sounds = SoundCatalog::builtIn())
{
    const auto v = js::get (ch, "glide");
    if (js::isNullish (v))
        return 0;
    const double g = js::toNumber (v);
    return g > 0 && canGlide (ch, sounds) ? glideSeconds (g) : 0;
}

// One sound carried on through connected notes, unless said otherwise, for sounds that last as long as their note;
// ones that die away (plucks, keys, bells, 808s) start again on every note, or the later notes would be silent.
inline bool glideLegato (const juce::var& ch, const SoundCatalog& sounds = SoundCatalog::builtIn())
{
    if (const auto v = js::get (ch, "glideLeg"); ! js::isNullish (v))
        return js::truthy (v);
    if (js::get (ch, "type").toString() == "sampler")
        return js::truthy (js::get (js::get (ch, "smp"), "loop"));
    const auto* s = sounds.find (js::get (ch, "type").toString());
    if (s == nullptr)
        return false;
    if (s->organic())
        return js::get (s->params, "play").toString() == "hold";
    return s->cat == "Leads" || s->cat == "Pads" || s->cat == "Bass" || s->cat == "Strings & Brass" || s->cat == "Vox";
}

inline bool glideAlways (const juce::var& ch) { return js::truthy (js::get (ch, "glideAlways")); }

// The notes of one pattern cell as one voice plays them: in order, the highest where several start together, and what
// happens from each note on. Times in steps.
class GlideLine
{
public:
    struct Note { double s, e, p; };
    struct Change { double at, pitch; };
    struct From
    {
        bool plays = false;          // (false: another note that starts with it is higher)
        bool connected = false;      // it touches the notes before it...
        double before = 0;           // ...which were at this pitch
        double cover = 0;            // where the connected notes from here on end
        bool last = true;            // none of them starts after this one
        double until = 0;            // where this note's own part ends (the next start, or cover)
        std::vector<Change> returns; // back to a note still held, when a shorter one on top of it ends
    };
    static constexpr double touch = .06; // steps: notes this close count as connected

    explicit GlideLine (const juce::Array<juce::var>& all, double limit = 1e9) // limit: where the pattern or clip ends
    {
        for (auto& n : all)
            if (const double s = js::toNumber (n, "s"), l = js::toNumber (n, "l"); s < limit - 1e-6 && l > 0)
                notes.push_back ({ s, s + l, js::toNumber (n, "p") });
        std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.s != b.s ? a.s < b.s : a.p > b.p; });
        notes.erase (std::unique (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return b.s - a.s < 1e-6; }), notes.end());
    }

    const std::vector<Note>& line() const noexcept { return notes; }

    From from (double s, double p) const
    {
        From f;
        const auto it = std::find_if (notes.begin(), notes.end(), [s, p] (const Note& n) { return std::abs (n.s - s) < 1e-6 && n.p == p; });
        if (it == notes.end())
            return f;
        const auto i = static_cast<size_t> (it - notes.begin());
        f.plays = true;
        // the notes before it: the latest that still sounds here, else the one that ended last just now
        double latestEnd = -1e9;
        for (size_t k = 0; k < i; ++k)
            if (notes[k].e > s + 1e-6)
            {
                f.connected = true;
                f.before = notes[k].p;
                latestEnd = 1e9;
            }
            else if (notes[k].e >= s - touch && notes[k].e >= latestEnd)
            {
                f.connected = true;
                f.before = notes[k].p;
                latestEnd = notes[k].e;
            }
        for (size_t k = 0; k <= i; ++k)
            f.cover = std::max (f.cover, notes[k].e);
        const double next = i + 1 < notes.size() ? notes[i + 1].s : 1e9;
        const double held = f.cover;
        for (size_t k = i + 1; k < notes.size() && notes[k].s <= f.cover + touch; ++k)
        {
            f.cover = std::max (f.cover, notes[k].e);
            f.last = false;
        }
        f.until = f.last ? held : next;
        for (auto cur = notes[i];;)
        {
            const Note* back = nullptr;
            if (cur.e < next - 1e-6)
                for (size_t k = 0; k < i; ++k)
                    if (notes[k].e > cur.e + 1e-6)
                        back = &notes[k]; // (the latest start wins)
            if (back == nullptr)
                break;
            f.returns.push_back ({ cur.e, back->p });
            cur = *back;
        }
        return f;
    }

private:
    std::vector<Note> notes; // by start
};
} // namespace bb::model
