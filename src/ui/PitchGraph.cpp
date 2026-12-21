#include "ui/PitchGraph.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "vocals/TakeStore.h"
#include "vocals/VocalProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bb::ui
{
namespace
{
const juce::Colour accent (0xff5fd6bd), pink (0xffff8fc8);
const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
juce::String noteName (double m)
{
    const int r = static_cast<int> (std::lround (m));
    return juce::String (names[((r % 12) + 12) % 12]) + juce::String (r / 12 - 1);
}
double midiOf (double hz) { return 69 + 12 * std::log2 (hz / 440); }
void tag (juce::Graphics& g, const juce::String& s, float x, float y)
{
    g.setFont (font (Face::interMedium, 12));
    const float w = static_cast<float> (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), s)) + 12;
    g.setColour (juce::Colour (0xe014171c));
    g.fillRoundedRectangle (x, y - 13, w, 19, 6);
    g.setColour (colours::ink);
    g.drawText (s, juce::Rectangle<float> (x + 6, y - 13, w, 19), juce::Justification::centredLeft, false);
}
} // namespace

const std::vector<dsp::vdsp::Segment>& PitchGraph::segs()
{
    const auto info = vocals::VocalProcessor::shared().info (takeId);
    if (! info || info->curve.note.empty())
    {
        segList.clear();
        curveKey.clear();
        return segList;
    }
    // the segments are worked out again when the curve changes (vocals.js segsOf)
    const auto& N = info->curve.note; // compared as bytes: the gaps are NaN, which never equals itself
    if (curveKey.size() != N.size() || std::memcmp (curveKey.data(), N.data(), N.size() * sizeof (float)) != 0)
    {
        curveKey = info->curve.note;
        segList = dsp::vdsp::segments (info->curve);
        hover = -1;
    }
    return segList;
}

double PitchGraph::editAt (const dsp::vdsp::Segment& s) const
{
    const int mid = (s.a + s.b) >> 1;
    if (auto* ed = js::get (model::take (state.project(), takeId), "edits").getArray())
        for (auto& e : *ed)
            if (js::toNumber (e, "a") <= mid && js::toNumber (e, "b") >= mid)
                return js::toNumber (e, "d");
    return 0;
}

void PitchGraph::moveNote (const dsp::vdsp::Segment& s, int d)
{
    auto tk = model::take (state.project(), takeId);
    if (! js::truthy (tk))
        return;
    state.commit();
    juce::Array<juce::var> keep;
    if (auto* ed = js::get (tk, "edits").getArray())
        for (auto& e : *ed)
            if (js::toNumber (e, "b") < s.a || js::toNumber (e, "a") > s.b)
                keep.add (e);
    if (d != 0)
    {
        auto e = js::object();
        js::set (e, "a", s.a);
        js::set (e, "b", s.b);
        js::set (e, "d", d);
        keep.add (e);
    }
    if (keep.isEmpty())
    {
        if (auto* o = tk.getDynamicObject())
            o->removeProperty ("edits");
    }
    else
        js::set (tk, "edits", keep);
    state.changed();
}

void PitchGraph::paint (juce::Graphics& g)
{
    const float W = static_cast<float> (getWidth()), H = static_cast<float> (getHeight());
    g.fillAll (colours::bg0);
    valid.reset();
    const auto& S = state.project();
    const auto tk = model::take (S, takeId);
    const auto ch = model::chan (S, js::get (tk, "ch"));
    g.setFont (font (Face::interMedium, 12));
    g.setColour (juce::Colour (0xff8b93a3));
    const auto say = [&] (const juce::String& s, float x) { g.drawText (s, juce::Rectangle<float> (x, 0, W - x - 10, H), juce::Justification::centredLeft, true); };
    if (! js::truthy (tk))
        return say ("Your vocal shows up here: the notes you sang, and where auto-tune moves them.", 16);
    const auto raw = vocals::TakeStore::shared().find (takeId);
    if (raw == nullptr)
        return say ("This take's audio isn't stored on this computer.", 16);
    const float KW = 44, gw = W - KW;
    const double dur = std::max (.1, js::toNumber (tk, "dur"));
    // the waveform along the bottom
    {
        g.setColour (pink.withAlpha (.16f));
        const float base = H - 4, hh = H * .22f;
        const auto& x = raw->raw;
        const int cols = std::max (1, static_cast<int> (gw));
        for (int c = 0; c < cols; ++c)
        {
            const size_t a = x.size() * static_cast<size_t> (c) / static_cast<size_t> (cols), b = std::max (a + 1, x.size() * static_cast<size_t> (c + 1) / static_cast<size_t> (cols));
            float v = 0;
            for (size_t i = a; i < b && i < x.size(); i += 4)
                v = std::max (v, std::abs (x[i]));
            v = std::min (1.0f, v);
            g.fillRect (KW + static_cast<float> (c), base - v * hh, 1.0f, std::max (1.0f, v * hh));
        }
    }
    const auto info = vocals::VocalProcessor::shared().info (takeId);
    if (! info)
        return say (status.isNotEmpty() ? status + "..." : juce::String ("Finding the notes..."), KW + 12);
    const auto& an = info->pitch;
    std::vector<double> ms;
    for (auto f : an.f0)
        if (f > 0)
            ms.push_back (midiOf (f));
    if (ms.empty())
        return say ("No sung notes found in this take.", KW + 12);
    std::sort (ms.begin(), ms.end());
    int lo = static_cast<int> (std::floor (ms[static_cast<size_t> (static_cast<double> (ms.size()) * .03)])) - 3;
    int hi = static_cast<int> (std::ceil (ms[static_cast<size_t> (static_cast<double> (ms.size()) * .97)])) + 3;
    if (hi - lo < 14)
    {
        const double c = (hi + lo) / 2.0;
        lo = static_cast<int> (std::floor (c - 7));
        hi = lo + 14;
    }
    geo = { KW, gw, (H - 8) / static_cast<float> (hi - lo + 1), dur, an.hop, lo, hi };
    valid = geo;
    const float rh = geo.rh;
    const auto mask = js::truthy (ch) ? vocals::maskOf (S, ch) : std::array<bool, 12> { true, true, true, true, true, true, true, true, true, true, true, true };
    const bool tuneOn = js::truthy (js::get (js::get (js::get (ch, "vox"), "tune"), "on"));
    for (int m = hi; m >= lo; --m)
    {
        const float y = static_cast<float> (hi - m) * rh + 4;
        const int pc = ((m % 12) + 12) % 12;
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10, out = tuneOn && ! mask[static_cast<size_t> (pc)];
        g.setColour (out ? juce::Colour (0xff15181d) : black ? juce::Colour (0xff1c2027) : juce::Colour (0xff20242c));
        g.fillRect (KW, y, gw, rh);
        g.setColour (juce::Colour (0xff272c35));
        g.fillRect (KW, y + rh - 1, gw, 1.0f);
        if (rh >= 13 || (rh >= 8 && (pc == 0 || pc == 4 || pc == 7)) || pc == 0)
        {
            g.setColour (out ? juce::Colour (0xff4a5160) : juce::Colour (0xff9aa2b1));
            g.drawText (noteName (m), juce::Rectangle<float> (6, y, KW - 8, rh), juce::Justification::centredLeft, false);
        }
    }
    // the notes: what auto-tune aims for (or, with it off, the nearest note), each one draggable
    const auto& sg = segs();
    const double hop = an.hop;
    for (int k = 0; k < static_cast<int> (sg.size()); ++k)
    {
        const auto& s = sg[static_cast<size_t> (k)];
        if (! (s.n >= lo - 1 && s.n <= hi + 1))
            continue;
        const float x0 = xOf (s.a * hop), x1 = xOf ((s.b + 1) * hop);
        const bool hov = hover == k || drag == k;
        g.setColour (tuneOn ? accent.withAlpha (hov ? .34f : .15f) : hov ? pink.withAlpha (.28f) : juce::Colours::white.withAlpha (.06f));
        const juce::Rectangle<float> r (x0, yOf (s.n) - rh / 2 + 1, std::max (2.0f, x1 - x0), rh - 2);
        g.fillRoundedRectangle (r, std::min (4.0f, rh / 3));
        if (editAt (s) != 0)
        {
            juce::Path p;
            p.addRoundedRectangle (r, std::min (4.0f, rh / 3));
            juce::Path dashed;
            const float dl[] { 3, 2 };
            juce::PathStrokeType (1).createDashedStroke (dashed, p, dl, 2);
            g.setColour (tuneOn ? accent : pink);
            g.fillPath (dashed);
        }
    }
    // harmony voices: thin outlines where each one sings
    juce::StringArray hv;
    for (auto k : { "a", "b" })
    {
        const auto c = js::get (js::get (js::get (ch, "vox"), "harm"), k).toString();
        if (c.isNotEmpty() && c != "off")
            hv.add (c);
    }
    if (! hv.isEmpty())
    {
        g.setColour (pink.withAlpha (.55f));
        for (auto& s : sg)
            for (auto& code : hv)
            {
                const double hn = s.n + dsp::vdsp::harmInterval (s.n, code, mask);
                if (s.b - s.a < 8 || ! (hn >= lo && hn <= hi))
                    continue;
                const float x0 = xOf (s.a * hop), x1 = xOf ((s.b + 1) * hop);
                juce::Path p, dashed;
                p.addRoundedRectangle (x0 + .5f, yOf (hn) - rh / 2 + 1.5f, std::max (2.0f, x1 - x0 - 1), rh - 3, std::min (4.0f, rh / 3));
                const float dl[] { 4, 3 };
                juce::PathStrokeType (1).createDashedStroke (dashed, p, dl, 2);
                g.fillPath (dashed);
            }
    }
    // a jump of more than 4 semitones between frames starts a new stroke instead of a vertical line
    const auto& cur = info->curve;
    const auto line = [&] (auto fn, juce::Colour c, float w)
    {
        juce::Path p;
        double last = 0;
        bool have = false;
        for (size_t i = 0; i < an.f0.size(); ++i)
        {
            double m = 0;
            if (! fn (i, m) || ! std::isfinite (m))
            {
                have = false;
                continue;
            }
            const float x = xOf (static_cast<double> (i) * hop), y = yOf (m);
            if (have && std::abs (m - last) < 4)
                p.lineTo (x, y);
            else
                p.startNewSubPath (x, y);
            last = m;
            have = true;
        }
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    line ([&] (size_t i, double& m) { return an.f0[i] > 0 && (m = midiOf (an.f0[i]), true); }, juce::Colour (0xff7d8596), 1.5f);
    if (! cur.shift.empty())
        line ([&] (size_t i, double& m) { return an.f0[i] > 0 && i < cur.shift.size() && (m = midiOf (an.f0[i]) + cur.shift[i], true); }, accent, 2.2f);
    // a note being dragged: where it will go
    if (drag >= 0 && drag < static_cast<int> (sg.size()) && dragDy != 0)
    {
        const auto& s = sg[static_cast<size_t> (drag)];
        const float x0 = xOf (s.a * hop), x1 = xOf ((s.b + 1) * hop), y = yOf (s.n + dragDy);
        const juce::Rectangle<float> r (x0, y - rh / 2 + 1, std::max (2.0f, x1 - x0), rh - 2);
        g.setColour (juce::Colours::white.withAlpha (.22f));
        g.fillRoundedRectangle (r, 4);
        g.setColour (juce::Colours::white);
        g.drawRoundedRectangle (r, 4, 1.5f);
        tag (g, noteName (s.n) + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + noteName (s.n + dragDy), std::min (W - 90, x1 + 6), y + 4);
    }
    // what's under the pointer: time, the sung note and how far off it is, and where it's tuned to
    if (drag < 0 && mouse.x >= KW && mouse.x < W && ! an.f0.empty())
    {
        const auto i = static_cast<size_t> (juce::jlimit (0, static_cast<int> (an.f0.size()) - 1, static_cast<int> ((mouse.x - KW) / gw * dur / hop)));
        const double t = static_cast<double> (i) * hop;
        g.setColour (juce::Colours::white.withAlpha (.18f));
        g.fillRect (mouse.x, 0.0f, 1.0f, H);
        juce::String s = juce::String (static_cast<int> (t / 60)) + ":" + juce::String (std::fmod (t, 60.0), 1).paddedLeft ('0', 4);
        if (an.f0[i] > 0)
        {
            const double m = midiOf (an.f0[i]);
            const int c = static_cast<int> (std::lround ((m - std::round (m)) * 100));
            s << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 sung ")) << noteName (m) << " " << (c >= 0 ? "+" : juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92"))) << std::abs (c)
              << juce::String (juce::CharPointer_UTF8 ("\xc2\xa2"));
            if (tuneOn && i < cur.target.size() && std::isfinite (cur.target[i]))
                s << juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) << noteName (cur.target[i]);
        }
        g.setFont (font (Face::interMedium, 12));
        tag (g, s, std::min (W - static_cast<float> (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), s)) - 22, mouse.x + 8), 18);
    }
    // the key
    g.setFont (font (Face::interMedium, 13));
    const auto key = [&] (const juce::String& s, float x, juce::Colour c, bool dashed)
    {
        g.setColour (juce::Colour (0xff8b93a3));
        g.drawText (s, juce::Rectangle<float> (x + 20, 4, 70, 16), juce::Justification::centredLeft, false);
        g.setColour (c);
        if (dashed)
            for (float d = 0; d < 14; d += 7)
                g.fillRect (x + d, 11.0f, 4.0f, 1.0f);
        else
            g.fillRect (x, 11.0f, 14.0f, 2.0f);
    };
    key ("Sung", W - 140, juce::Colour (0xff7d8596), false);
    if (! cur.shift.empty())
        key ("Tuned", W - 84, accent, false);
    if (! hv.isEmpty())
        key ("Harmony", W - 234, pink.withAlpha (.8f), true);
}

int PitchGraph::hit (juce::Point<float> p)
{
    if (! valid)
        return -1;
    const auto& sg = segs();
    for (int k = 0; k < static_cast<int> (sg.size()); ++k)
    {
        const auto& s = sg[static_cast<size_t> (k)];
        const float x0 = xOf (s.a * geo.hop), x1 = xOf ((s.b + 1) * geo.hop), yc = yOf (s.n);
        if (p.x >= x0 - 2 && p.x <= x1 + 2 && std::abs (p.y - yc) <= std::max (5.0f, geo.rh / 2 + 1))
            return k;
    }
    return -1;
}

void PitchGraph::mouseMove (const juce::MouseEvent& e)
{
    mouse = e.position;
    hover = hit (e.position);
    setMouseCursor (hover >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void PitchGraph::mouseExit (const juce::MouseEvent&)
{
    mouse = { -1, -1 };
    hover = -1;
    repaint();
}

void PitchGraph::mouseDown (const juce::MouseEvent& e)
{
    drag = hit (e.position);
    dragDy = 0;
    dragY0 = e.position.y;
}

void PitchGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (drag < 0 || ! valid)
        return;
    dragDy = static_cast<int> (std::lround ((dragY0 - e.position.y) / geo.rh));
    repaint();
}

void PitchGraph::mouseUp (const juce::MouseEvent&)
{
    const auto& sg = segs();
    if (drag >= 0 && drag < static_cast<int> (sg.size()) && dragDy != 0)
    {
        const auto s = sg[static_cast<size_t> (drag)];
        // the drag adds to what the note was already moved by
        moveNote (s, static_cast<int> (std::lround (editAt (s))) + dragDy);
    }
    drag = -1;
    dragDy = 0;
    repaint();
}

void PitchGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = hit (e.position);
    if (k >= 0 && editAt (segs()[static_cast<size_t> (k)]) != 0)
        moveNote (segs()[static_cast<size_t> (k)], 0);
}
} // namespace bb::ui
