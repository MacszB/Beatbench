#include "ui/Playlist.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "vocals/TakeStore.h"

namespace bb::ui
{
namespace
{
// list.js (k.off || 0): a clip that plays from its start keeps no off (a missing number is NaN here, as in JS)
double offOf (const juce::var& k)
{
    const double v = js::toNumber (k, "off");
    return std::isnan (v) ? 0.0 : v;
}
} // namespace

namespace
{
const juce::Colour pcol[] = { juce::Colour (0xfff0717d), juce::Colour (0xff5fd6bd), juce::Colour (0xff8193f5), juce::Colour (0xfff3a65f),
                              juce::Colour (0xffcf86ec), juce::Colour (0xffe9cf6a), juce::Colour (0xff6fd3e2), juce::Colour (0xfff08fb5) }; // B.PCOL
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }

juce::Colour patternColour (const juce::var& S, const juce::var& p)
{
    if (js::get (p, "color").isString())
        return hex (js::get (p, "color").toString());
    const auto* pats = js::get (S, "patterns").getArray();
    const int i = pats != nullptr ? std::max (0, pats->indexOf (p)) : 0;
    return pcol[i % 8]; // B.pcol
}
juce::Colour accentOf (juce::Component& c)
{
    auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&c.getLookAndFeel());
    return lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
}
juce::String dot() { return juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")); }
} // namespace

Playlist::Playlist (model::ProjectState& st) : state (st) { startTimerHz (30); }

int Playlist::tracks() const
{
    const auto* t = js::get (state.project(), "tracks").getArray();
    return t != nullptr ? t->size() : 0;
}

void Playlist::movePlayhead() // (with the screen while it plays; the timer for the rest)
{
    // the playhead moves while playing in Song mode; Follow keeps it in view
    double ph = playheadStep ? playheadStep() : -1;
    if (line.kind != 0 && line.moved)
    {
        // near an edge the view follows the drag
        const int over = line.x > getWidth() - 24 ? line.x - (getWidth() - 24) : line.x < TLW + 10 ? line.x - (TLW + 10) : 0;
        if (over != 0 && (over > 0 || scrollX > 0))
        {
            scrollX = std::max (0.0, scrollX + juce::jlimit (-24, 24, over / 2 + (over > 0 ? 2 : -2)));
            lineMove();
            repaint();
            if (onViewChange)
                onViewChange();
        }
        if (line.kind == 'p')
            ph = ph >= 0 ? line.s : -1;
    }
    else if (settleStep >= 0)
    {
        if (ph < 0 || juce::Time::getMillisecondCounter() > settleUntil || (ph >= settleStep - 1 && ph < settleStep + 3))
            settleStep = -1;
        else
            ph = settleStep;
    }
    if (ph != lastPlayhead)
    {
        // only the playhead's old and new columns are drawn again (the whole view only when it scrolls)
        const double sx0 = scrollX;
        const auto colAt = [this] (double step) { return juce::Rectangle<int> (static_cast<int> (TLW + step * stepWidth() - scrollX) - 6, 0, 12, getHeight()); };
        const auto oldCol = lastPlayhead >= 0 ? colAt (lastPlayhead) : juce::Rectangle<int>();
        lastPlayhead = ph;
        if (follow && ph >= 0 && js::get (state.project(), "mode").toString() == "song" && drag.prime.isVoid() && ! ruler.on && line.kind == 0)
        {
            const double x = TLW + ph * stepWidth() - scrollX;
            if (x > getWidth() - 30 || x < TLW)
            {
                scrollX = std::max (0.0, ph * stepWidth() - (getWidth() - TLW) * .08);
                if (onViewChange)
                    onViewChange();
            }
        }
        if (scrollX != sx0 || ph < 0)
            repaint();
        else
        {
            const auto moved = [this] (juce::Rectangle<int> r) { if (onPlayheadMoved) onPlayheadMoved (r); else repaint (r); };
            moved (oldCol);
            moved (colAt (ph));
        }
    }
}

juce::Rectangle<float> Playlist::clipRect (const juce::var& k) const
{
    const double sw = stepWidth();
    return { static_cast<float> (TLW + js::toNumber (k, "s") * sw + 1 - scrollX), static_cast<float> (RU + js::toNumber (k, "t") * trackH + 3 - scrollY),
             static_cast<float> (std::max (3.0, model::clipLen (state.project(), k) * sw - 2)), static_cast<float> (trackH - 6) };
}

int Playlist::clipAt (juce::Point<int> p, char* edge) const
{
    if (edge != nullptr)
        *edge = 0;
    const auto* clips = js::get (state.project(), "clips").getArray();
    if (clips == nullptr || p.y + scrollY >= lanesTop() || p.y < RU || p.x < TLW)
        return -1;
    const int t = trackAt (p.y);
    const double s = stepAt (p.x);
    for (int i = clips->size(); --i >= 0;)
    {
        const auto& k = clips->getReference (i);
        if (! model::clipOk (state.project(), k) || static_cast<int> (js::toNumber (k, "t")) != t)
            continue;
        const double ks = js::toNumber (k, "s"), L = model::clipLen (state.project(), k);
        if (s >= ks && s < ks + L)
        {
            if (edge != nullptr)
            {
                // list.js edgeOf: within 7 px (a quarter of a short clip) of either end
                const double x = p.x - TLW + scrollX, ex = std::min (7.0, L * stepWidth() / 4);
                if (x - ks * stepWidth() < ex)
                    *edge = 'L';
                else if ((ks + L) * stepWidth() - x < ex)
                    *edge = 'R';
            }
            return i;
        }
    }
    return -1;
}

double Playlist::fineOf (const juce::MouseEvent& e, const juce::var& k) const
{
    // with snap off (or Alt held) vocal clips move in 1/16 steps, so they can sit exactly where they belong
    if (js::truthy (js::get (k, "a")) && (e.mods.isAltDown() || ! snapOn))
        return 1.0 / 16;
    return snapOf (e);
}

void Playlist::grow (const juce::var& k)
{
    auto& S = state.project();
    const double end = js::toNumber (k, "s") + model::clipLen (S, k);
    if (end / 16 > js::toNumber (S, "bars") - 2)
        js::set (S, "bars", std::ceil (end / 16) + 8);
}

void Playlist::tidy (juce::var& k)
{
    // list.js tidy: a clip that plays its whole pattern or take keeps no len or off
    const auto& S = state.project();
    if (js::truthy (js::get (k, "a")))
    {
        const auto t = model::take (S, js::get (k, "a"));
        if (js::truthy (t) && ! (offOf (k) > 1e-4) && (js::isNullish (js::get (k, "len")) || std::abs (js::toNumber (k, "len") - js::toNumber (t, "dur")) < 1e-4))
        {
            js::remove (k, "len");
            js::remove (k, "off");
        }
        return;
    }
    const auto p = model::pat (S, js::get (k, "p"));
    if (js::truthy (p) && offOf (k) == 0 && js::toNumber (k, "len") == js::toNumber (p, "len"))
    {
        js::remove (k, "len");
        js::remove (k, "off");
    }
}

bool Playlist::sliceAt (const juce::var& k, double s)
{
    // list.js sliceAt: the clip in two at step s
    auto& S = state.project();
    const double ks = js::toNumber (k, "s"), L = model::clipLen (S, k);
    if (s <= ks || s >= ks + L)
        return false;
    state.commit();
    auto* clips = js::get (S, "clips").getArray();
    auto kk = k;
    if (js::truthy (js::get (k, "a")))
    {
        const double sec = (s - ks) * model::stepSec (S), tot = model::clipSec (S, k);
        clips->add (js::obj ({ { "t", js::get (k, "t") }, { "s", s }, { "a", js::get (k, "a") }, { "off", offOf (k) + sec }, { "len", tot - sec } }));
        js::set (kk, "len", sec);
        return true;
    }
    const auto p = model::pat (S, js::get (k, "p"));
    const double first = s - ks, plen = std::max (1.0, js::toNumber (p, "len"));
    auto nk = js::obj ({ { "t", js::get (k, "t") }, { "s", s }, { "p", js::get (k, "p") }, { "off", std::fmod (offOf (k) + first, plen) }, { "len", L - first } });
    js::set (kk, "len", first);
    tidy (kk);
    tidy (nk);
    clips->add (nk);
    return true;
}

void Playlist::setTool (const juce::String& t)
{
    tool = t;
    cutAt = -1;
    repaint();
    if (onViewChange)
        onViewChange();
}

void Playlist::fit()
{
    // list.js fit: every clip across, every used track down
    const auto& S = state.project();
    double end = 0;
    int used = 4;
    if (auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            if (model::clipOk (S, k))
            {
                end = std::max (end, js::toNumber (k, "s") + model::clipLen (S, k));
                used = std::max (used, static_cast<int> (js::toNumber (k, "t")) + 1);
            }
    const int lanes = js::get (S, "autos").isArray() ? js::get (S, "autos").getArray()->size() : 0;
    if (end <= 0)
    {
        zoom = 1;
        trackH = 50;
    }
    else
    {
        zoom = juce::jlimit (.125, 8.0, (getWidth() - TLW) / (std::ceil (end / 16) * 64) * .97);
        trackH = juce::jlimit (28, 140, static_cast<int> ((getHeight() - RU - lanes * AH - 6) / used));
    }
    scrollX = scrollY = 0;
    repaint();
    if (onViewChange)
        onViewChange();
    if (onToast)
        onToast (end > 0 ? "Showing the whole song" : juce::String (juce::CharPointer_UTF8 ("Nothing placed yet \xc2\xb7 showing the start")));
}

void Playlist::zoomBy (double f)
{
    const double mid = stepAt (TLW + (getWidth() - TLW) / 2);
    zoom = juce::jlimit (.125, 8.0, zoom * f);
    scrollX = std::max (0.0, mid * stepWidth() - (getWidth() - TLW) / 2.0);
    repaint();
    if (onViewChange)
        onViewChange();
}

void Playlist::showRange (double a, double b)
{
    zoom = juce::jlimit (.125, 8.0, (getWidth() - TLW) / std::max (1.0, (b - a)) / 4);
    scrollX = std::max (0.0, a * stepWidth());
    repaint();
    if (onViewChange)
        onViewChange();
}

const std::vector<float>* Playlist::peaksOf (const juce::String& id)
{
    if (auto it = peaks.find (id); it != peaks.end())
        return &it->second;
    const auto a = vocals::TakeStore::shared().find (id);
    if (a == nullptr)
        return nullptr;
    const int hop = std::max (1, static_cast<int> (a->sampleRate / 200));
    std::vector<float> p ((a->raw.size() + static_cast<size_t> (hop) - 1) / static_cast<size_t> (hop), 0.0f);
    for (size_t i = 0; i < a->raw.size(); ++i)
        p[i / static_cast<size_t> (hop)] = std::max (p[i / static_cast<size_t> (hop)], std::abs (a->raw[i]));
    return &(peaks[id] = std::move (p));
}

void Playlist::drawAudioClip (juce::Graphics& g, const juce::var& k, bool trackMuted)
{
    // list.js drawAudioClip: the track's colour, "Track · Take" on top, the waveform under it
    const auto& S = state.project();
    const auto take = model::take (S, js::get (k, "a"));
    if (! js::truthy (take))
        return;
    const auto ch = model::chan (S, js::get (take, "ch"));
    const auto col = js::truthy (ch) ? hex (js::get (ch, "color").toString()) : juce::Colour (0xffff8fc8);
    const auto r = clipRect (k);
    if (r.getRight() < TLW || r.getX() > getWidth())
        return;
    const float a = trackMuted || js::truthy (js::get (ch, "mute")) ? .35f : 1.0f;
    g.setColour (col.withAlpha (.2f * a));
    g.fillRoundedRectangle (r, 5);
    g.setColour (col.withAlpha (a));
    g.fillRoundedRectangle (r.withHeight (17), 5);
    g.fillRect (r.withTrimmedTop (9).withHeight (8));
    g.saveState();
    g.reduceClipRegion (r.toNearestInt());
    g.setColour (juce::Colour (0xff10131a).withAlpha (a));
    g.setFont (font (Face::interSemiBold, 13));
    g.drawText ((js::truthy (ch) ? js::get (ch, "name").toString() + dot() : juce::String()) + js::get (take, "name").toString(), r.withTrimmedLeft (6).withHeight (17),
                juce::Justification::centredLeft, false);
    const float top = r.getY() + 19, hh = r.getHeight() - 21, mid = top + hh / 2;
    if (const auto* pk = peaksOf (js::get (take, "id").toString()); pk != nullptr && hh > 2)
    {
        const double off = offOf (k), sps = model::stepSec (S), sw = stepWidth();
        g.setColour (col.withAlpha (a));
        const int px0 = static_cast<int> (std::max (r.getX(), static_cast<float> (TLW))), px1 = static_cast<int> (std::min (r.getRight(), static_cast<float> (getWidth())));
        for (int px = px0; px < px1; ++px)
        {
            const auto i0 = static_cast<long long> ((off + (px - r.getX()) / sw * sps) * 200), i1 = std::max (i0 + 1, static_cast<long long> ((off + (px + 1 - r.getX()) / sw * sps) * 200));
            float m = 0;
            for (auto i = std::max (0LL, i0); i < i1 && i < static_cast<long long> (pk->size()); ++i)
                m = std::max (m, (*pk)[static_cast<size_t> (i)]);
            const float amp = std::min (1.0f, m * 1.35f) * hh / 2;
            if (amp > .35f)
                g.fillRect (static_cast<float> (px), mid - amp, 1.0f, amp * 2);
        }
    }
    else if (hh > 8)
    {
        g.setColour (juce::Colours::white.withAlpha (.6f));
        g.setFont (font (Face::interMedium, 12));
        g.drawText ("Audio isn't on this computer", r.withTrimmedLeft (6).withY (mid - 8).withHeight (16), juce::Justification::centredLeft, false);
    }
    g.restoreState();
    if (isSelected (k))
    {
        g.setColour (accentOf (*this));
        g.drawRoundedRectangle (r.reduced (.75f), 5, 2.0f);
    }
}

void Playlist::paintPlayhead (juce::Graphics& g) // (on top of the finished picture: the line, and its handle in the ruler)
{
    if (lastPlayhead < 0 || js::get (state.project(), "mode").toString() != "song" || ! g.reduceClipRegion (getLocalBounds().withTrimmedLeft (TLW)))
        return;
    const float px = static_cast<float> (TLW + lastPlayhead * stepWidth() - scrollX);
    g.setColour (juce::Colours::white.withAlpha (.9f));
    g.fillRect (px, static_cast<float> (RU), 1.5f, static_cast<float> (getHeight()));
    juce::Path cap;
    cap.addRoundedRectangle (px - 5, 3.0f, 11, 13, 3);
    cap.addTriangle (px - 5, 15.0f, px + 6, 15.0f, px + .5f, RU - 1.0f);
    g.setColour (line.kind == 'p' ? accentOf (*this).brighter (.3f) : juce::Colours::white);
    g.fillPath (cap);
}

void Playlist::paint (juce::Graphics& g)
{
    const auto& S = state.project();
    const double BW = barWidth(), sw = stepWidth();
    const int bars = static_cast<int> (js::toNumber (S, "bars") > 0 ? js::toNumber (S, "bars") : model::songLen (S) / 16);
    const auto* tracks = js::get (S, "tracks").getArray();
    const int nTracks = tracks != nullptr ? tracks->size() : 0;
    const auto* autos = js::get (S, "autos").getArray();
    const int nLanes = autos != nullptr ? autos->size() : 0;
    const auto area = getLocalBounds().withTrimmedLeft (TLW).withTrimmedTop (RU);
    const float LY = static_cast<float> (lanesTop() - scrollY), H = LY + nLanes * AH;
    const auto acc = accentOf (*this);

    g.fillAll (juce::Colour (0xff1b1e24));
    // rows, lanes and lines (drawBg)
    g.saveState();
    g.reduceClipRegion (area);
    for (int t = 0; t < nTracks; ++t)
    {
        const int y = static_cast<int> (RU + t * trackH - scrollY);
        g.setColour (t % 2 ? juce::Colour (0xff242932) : juce::Colour (0xff272c36));
        g.fillRect (area.getX(), y, area.getWidth(), trackH);
        g.setColour (juce::Colour (0xff1d2128));
        g.fillRect (area.getX(), y + trackH - 1, area.getWidth(), 1);
    }
    for (int i = 0; i < nLanes; ++i)
    {
        const int y = static_cast<int> (LY + i * AH);
        g.setColour (i % 2 ? juce::Colour (0xff1e2229) : juce::Colour (0xff20252d));
        g.fillRect (area.getX(), y, area.getWidth(), AH);
        g.setColour (juce::Colour (0xff16191e));
        g.fillRect (area.getX(), y + AH - 1, area.getWidth(), 1);
    }
    if (nLanes > 0)
    {
        g.setColour (juce::Colour (0xff111418));
        g.fillRect (static_cast<float> (area.getX()), LY, static_cast<float> (area.getWidth()), 2.0f);
    }
    const float y0 = static_cast<float> (RU), gh = std::max (0.0f, H - y0);
    for (int b = 0; b <= bars; ++b)
    {
        const double x = TLW + b * BW - scrollX;
        if (x > getWidth() + BW || x < TLW - BW)
            continue;
        if (sw >= 12)
            for (int q = 1; q < 16; ++q)
                if (q % 4)
                {
                    g.setColour (juce::Colour (0xff252a32));
                    g.fillRect (static_cast<float> (x + q * sw), y0, 1.0f, gh);
                }
        if (BW >= 32)
            for (int q = 1; q < 4; ++q)
            {
                g.setColour (juce::Colour (0xff2b303a));
                g.fillRect (static_cast<float> (x + q * BW / 4), y0, 1.0f, gh);
            }
        g.setColour (b % 4 == 0 ? juce::Colour (0xff4a5265) : juce::Colour (0xff323846));
        g.fillRect (static_cast<float> (x), y0, 1.0f, gh);
    }
    // the loop range, and the start marker's line
    if (const auto lp = js::get (S, "loop"); js::truthy (lp))
    {
        const float xa = static_cast<float> (TLW + js::toNumber (lp, "a") * sw - scrollX), xb = static_cast<float> (TLW + js::toNumber (lp, "b") * sw - scrollX);
        g.setColour (acc.withAlpha (.05f));
        g.fillRect (xa, y0, xb - xa, gh);
        g.setColour (acc.withAlpha (.5f));
        g.fillRect (xa, y0, 1.0f, gh);
        g.fillRect (xb - 1, y0, 1.0f, gh);
    }
    g.setColour (acc.withAlpha (.12f));
    g.fillRect (static_cast<float> (TLW + js::toNumber (S, "start") * BW - scrollX), y0, 1.0f, gh);

    // clips (drawClip): body at .24, a 17 px header with the name, mini events, the current pattern outlined
    if (const auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
        {
            const int tk = static_cast<int> (js::toNumber (k, "t"));
            const bool trackMuted = tracks != nullptr && tk < nTracks && js::truthy (js::get (tracks->getReference (tk), "mute"));
            if (js::truthy (js::get (k, "a")))
            {
                drawAudioClip (g, k, trackMuted);
                continue;
            }
            const auto p = model::pat (S, js::get (k, "p"));
            if (! js::truthy (p))
                continue;
            const auto r = clipRect (k);
            if (r.getRight() < TLW || r.getX() > getWidth() || ! g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (2)))
                continue;
            const auto col = patternColour (S, p);
            const int t = static_cast<int> (js::toNumber (k, "t"));
            const bool muted = tracks != nullptr && t < nTracks && js::truthy (js::get (tracks->getReference (t), "mute"));
            const float a = muted ? .35f : 1.0f;
            // a clip: its body a soft wash of its colour fading down, its name bar on top, a darker edge so
            // clips side by side stay apart (the roll's notes and Settings' cards)
            g.setGradientFill (juce::ColourGradient (col.withAlpha (.30f * a), 0, r.getY(), col.withAlpha (.16f * a), 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, 6);
            g.setColour (col.withAlpha (a));
            g.fillRoundedRectangle (r.withHeight (17), 6);
            g.fillRect (r.withTrimmedTop (9).withHeight (8));
            g.setColour (juce::Colours::white.withAlpha (.18f * a));
            g.fillRect (r.getX() + 6, r.getY() + 1, std::max (0.0f, r.getWidth() - 12), 1.0f);
            g.setColour (col.darker (.7f).withAlpha (.9f * a));
            g.drawRoundedRectangle (r.reduced (.5f), 6, 1);
            g.saveState();
            g.reduceClipRegion (r.toNearestInt());
            const double plen = js::toNumber (p, "len"), L = model::clipLen (S, k), off = offOf (k) > 0 ? offOf (k) : 0;
            g.setColour (juce::Colour (0xff10131a).withAlpha (a));
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (js::get (p, "name").toString() + (L != plen || off != 0 ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7")) : juce::String()),
                        r.withTrimmedLeft (6).withHeight (17), juce::Justification::centredLeft, false);
            // events: one row per channel that plays in the pattern, steps as blocks, notes as bars
            const auto data = js::get (p, "data");
            if (auto* obj = data.getDynamicObject())
            {
                const int rows = obj->getProperties().size();
                const float rh = std::min (5.0f, (r.getHeight() - 22) / std::max (rows, 1)), bh = std::max (rh - 1, 1.0f);
                int j = 0;
                for (auto& cell : obj->getProperties())
                {
                    const auto ch = model::chan (S, cell.name.toString());
                    const auto c = js::truthy (ch) ? hex (js::get (ch, "color").toString()) : colours::dim;
                    g.setColour (c.withAlpha (a));
                    const float y = r.getY() + 20 + j * rh;
                    for (double i = 0; i < L; ++i)
                    {
                        const int lc = static_cast<int> (std::fmod (off + i, plen));
                        const float xx = static_cast<float> (r.getX() + i * sw);
                        if (lc == 0 && i > 0)
                        {
                            g.setColour (juce::Colours::white.withAlpha (.22f));
                            g.fillRect (xx - 1, r.getY() + 18, 1.0f, r.getHeight() - 18);
                            g.setColour (c.withAlpha (a));
                        }
                        if (const auto* steps = js::get (cell.value, "steps").getArray(); steps != nullptr && lc < steps->size() && js::toNumber (steps->getReference (lc)) != 0)
                            g.fillRect (xx, y, std::max (2.0f, static_cast<float> (sw) - 1), bh);
                    }
                    if (const auto* notes = js::get (cell.value, "notes").getArray())
                        for (double rep = -off; rep < L; rep += plen)
                            for (auto& n : *notes)
                            {
                                const double s = rep + js::toNumber (n, "s");
                                if (s >= 0 && s < L)
                                    g.fillRect (static_cast<float> (r.getX() + s * sw), y, std::max (2.0f, static_cast<float> (std::min (js::toNumber (n, "l"), L - s) * sw - 1)), bh);
                            }
                    ++j;
                }
            }
            g.restoreState();
            if (isSelected (k))
            {
                auto* lfs = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
                g.setColour (lfs != nullptr ? lfs->accent() : juce::Colour (0xff5fd6bd));
                g.drawRoundedRectangle (r.reduced (.75f), 5, 2.0f);
            }
            else if (js::looseEquals (js::get (k, "p"), js::get (S, "cur")))
            {
                g.setColour (juce::Colours::white.withAlpha (.85f));
                g.drawRoundedRectangle (r.reduced (.75f), 5, 1.5f);
            }
            if (k == hoverClip && ! isSelected (k))
            {
                g.setColour (juce::Colours::white.withAlpha (.13f));
                g.fillRoundedRectangle (r, 5);
            }
        }

    // automation lanes (drawLane): the line, a light fill under it, the points
    for (int i = 0; i < nLanes; ++i)
    {
        const auto& a = autos->getReference (i);
        const auto* pts = js::get (a, "pts").getArray();
        if (pts == nullptr || pts->isEmpty())
            continue;
        const auto ch = js::get (a, "ch").toString();
        const auto col = ch == "g" ? juce::Colour (0xffdfe3ea) : js::truthy (model::chan (S, ch)) ? hex (js::get (model::chan (S, ch), "color").toString()) : juce::Colour (0xff888888);
        juce::Path lanePath;
        lanePath.startNewSubPath (static_cast<float> (TLW - scrollX), laneY (i, js::toNumber (pts->getReference (0), "v")));
        for (auto& p : *pts)
            lanePath.lineTo (static_cast<float> (TLW + js::toNumber (p, "s") * sw - scrollX), laneY (i, js::toNumber (p, "v")));
        lanePath.lineTo (static_cast<float> (TLW + bars * BW - scrollX), laneY (i, js::toNumber (pts->getReference (pts->size() - 1), "v")));
        auto fill = lanePath;
        const float bottom = LY + i * AH + AH - 1;
        fill.lineTo (static_cast<float> (TLW + bars * BW - scrollX), bottom);
        fill.lineTo (static_cast<float> (TLW - scrollX), bottom);
        fill.closeSubPath();
        g.setColour (col.withAlpha (.12f));
        g.fillPath (fill);
        g.setColour (col);
        g.strokePath (lanePath, juce::PathStrokeType (2.0f));
        for (auto& p : *pts)
        {
            const juce::Rectangle<float> dotR (static_cast<float> (TLW + js::toNumber (p, "s") * sw - scrollX) - 4.5f, laneY (i, js::toNumber (p, "v")) - 4.5f, 9, 9);
            g.setColour (juce::Colour (0xff16191e));
            g.fillEllipse (dotR);
            g.setColour (col);
            g.drawEllipse (dotR, 2.0f);
        }
    }
    // the slice tool's cut line
    if (cutAt >= 0)
    {
        g.setColour (juce::Colours::white.withAlpha (.85f));
        g.fillRect (static_cast<float> (TLW + cutAt * sw - scrollX), y0, 1.5f, std::max (0.0f, LY - y0));
    }
    if (const auto* cl = js::get (S, "clips").getArray(); (cl == nullptr || cl->isEmpty()) && ! boxSelecting)
        drawEmptyHint (g, area, "Click a row to place the pattern picked at the top left; drag a clip's end to make it longer");
    if (boxSelecting && boxMoved)
    {
        auto r = juce::Rectangle<int> (boxStart, boxEnd).toFloat();
        r = r.getIntersection ({ 0.0f, y0, static_cast<float> (getWidth()), std::max (0.0f, LY - y0) });
        g.setColour (acc.withAlpha (.12f));
        g.fillRect (r);
        g.setColour (acc.withAlpha (.85f));
        g.drawRect (r, 1);
    }
    g.restoreState();

    // the left column: tracks with their lights, then the automation lanes' names
    g.setColour (juce::Colour (0xff20242c));
    g.fillRect (0, RU, TLW, getHeight());
    g.setFont (font (Face::interMedium, 13));
    for (int t = 0; t < nTracks; ++t)
    {
        const int y = static_cast<int> (RU + t * trackH - scrollY);
        if (y + trackH < RU)
            continue;
        const auto& tr = tracks->getReference (t);
        const bool muted = js::truthy (js::get (tr, "mute"));
        g.setColour (muted ? juce::Colour (0xff3a404c) : acc);
        g.fillEllipse (10.0f, y + trackH / 2.0f - 5, 10, 10);
        g.setColour (muted ? colours::dim.withAlpha (.5f) : colours::ink);
        g.drawText (js::get (tr, "name").toString(), juce::Rectangle<int> (28, y, TLW - 32, trackH), juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xff1d2128));
        g.fillRect (0, y + trackH - 1, TLW, 1);
    }
    g.setFont (font (Face::interMedium, 12));
    for (int i = 0; i < nLanes; ++i)
    {
        const int y = static_cast<int> (LY + i * AH);
        const auto& a = autos->getReference (i);
        const auto ch = js::get (a, "ch").toString();
        const auto col = ch == "g" ? juce::Colour (0xffdfe3ea) : js::truthy (model::chan (S, ch)) ? hex (js::get (model::chan (S, ch), "color").toString()) : juce::Colour (0xff888888);
        g.setColour (col);
        g.fillRect (0, y, 3, AH - 1);
        g.setColour (colours::dim);
        g.drawFittedText (model::autoName (S, a), juce::Rectangle<int> (8, y, TLW - 30, AH), juce::Justification::centredLeft, 2, 1.0f);
        g.setColour (colours::dim.withAlpha (.8f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")), juce::Rectangle<int> (TLW - 22, y + AH / 2 - 10, 18, 20), juce::Justification::centred, false);
        g.setColour (juce::Colour (0xff16191e));
        g.fillRect (0, y + AH - 1, TLW, 1);
    }
    g.setColour (juce::Colour (0xff111418));
    g.fillRect (TLW - 1, RU, 1, getHeight());

    // the ruler, with the loop range and the start marker
    g.setColour (juce::Colour (0xff1a1e25));
    g.fillRect (0, 0, getWidth(), RU);
    g.saveState();
    g.reduceClipRegion (TLW, 0, getWidth() - TLW, RU);
    if (const auto lp = js::get (S, "loop"); js::truthy (lp))
    {
        g.setColour (acc.withAlpha (.28f));
        g.fillRect (static_cast<float> (TLW + js::toNumber (lp, "a") * sw - scrollX), 2.0f, static_cast<float> ((js::toNumber (lp, "b") - js::toNumber (lp, "a")) * sw), RU - 4.0f);
    }
    const int every = BW >= 28 ? 1 : BW >= 14 ? 4 : BW >= 7 ? 8 : 16;
    g.setFont (font (Face::interMedium, 13));
    for (int b = 0; b <= bars; ++b)
    {
        const float x = static_cast<float> (TLW + b * BW - scrollX);
        if (x < TLW - 1 || x > getWidth())
            continue;
        g.setColour (b % 4 == 0 ? juce::Colour (0xff4a5265) : juce::Colour (0xff323846));
        g.fillRect (x, b % 4 == 0 ? 8.0f : 15.0f, 1.0f, b % 4 == 0 ? RU - 8.0f : RU - 15.0f);
        if (b < bars && b % every == 0)
        {
            g.setColour (b % 4 == 0 ? juce::Colour (0xffc9ced8) : juce::Colour (0xff7d8596));
            g.drawText (juce::String (b + 1), static_cast<int> (x) + 5, 4, 40, 18, juce::Justification::centredLeft, false);
        }
    }
    const float sxm = static_cast<float> (TLW + js::toNumber (S, "start") * BW - scrollX);
    juce::Path tri;
    tri.addTriangle (sxm, RU - 11.0f, sxm + 11, RU - 11.0f, sxm, static_cast<float> (RU));
    g.setColour (acc);
    g.fillPath (tri);
    g.restoreState();
    g.setColour (juce::Colour (0xff111418));
    g.fillRect (0, RU - 1, getWidth(), 1);
}

bool Playlist::isSelected (const juce::var& k) const
{
    for (auto& x : selection)
        if (x.getDynamicObject() == k.getDynamicObject())
            return true;
    return false;
}

void Playlist::prune()
{
    const auto* clips = js::get (state.project(), "clips").getArray();
    for (int i = selection.size(); --i >= 0;)
    {
        bool found = false;
        if (clips != nullptr)
            for (auto& k : *clips)
                found = found || k.getDynamicObject() == selection.getReference (i).getDynamicObject();
        if (! found)
            selection.remove (i);
    }
}

bool Playlist::handleKey (const juce::KeyPress& key, juce::juce_wchar letter)
{
    auto* clips = js::get (state.project(), "clips").getArray();
    if (clips == nullptr)
        return false;
    prune();
    const bool ctrl = key.getModifiers().isCommandDown();
    const auto done = [this] { state.changed(); repaint(); };
    {
        // Home / End: to the start or the end of the song; Page Up / Down: a screen up or down (list.js keys)
        const auto* autos = js::get (state.project(), "autos").getArray();
        const double maxY = std::max (0.0, lanesTop() + (autos != nullptr ? autos->size() : 0) * AH - getHeight());
        const double page = (getHeight() - RU) * .9;
        const auto moved = [this] { repaint(); if (onViewChange) onViewChange(); return true; };
        if (key.isKeyCode (juce::KeyPress::homeKey)) { scrollX = 0; return moved(); }
        if (key.isKeyCode (juce::KeyPress::endKey)) { scrollX = std::max (0.0, model::songLen (state.project()) * stepWidth() - (getWidth() - TLW) * .8); return moved(); }
        if (key.isKeyCode (juce::KeyPress::pageUpKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY - page); return moved(); }
        if (key.isKeyCode (juce::KeyPress::pageDownKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY + page); return moved(); }
    }
    if (! ctrl && ! key.getModifiers().isAltDown())
    {
        // list.js key: P draw, C slice, E select, F fit
        if (letter == 'p' || letter == 'c' || letter == 'e')
        {
            setTool (letter == 'p' ? "draw" : letter == 'c' ? "slice" : "select");
            return true;
        }
        if (letter == 'f')
        {
            fit();
            return true;
        }
    }
    if (ctrl && letter == 'a')
    {
        selection.clear();
        for (auto& k : *clips)
            selection.add (k);
        repaint();
        return true;
    }
    if (ctrl && letter == 'd')
    {
        selection.clear();
        repaint();
        return true;
    }
    const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
    const auto nClips = [] (int n) { return juce::String (n) + (n == 1 ? " clip" : " clips"); };
    const auto toast = [this] (const juce::String& t) { if (onToast) onToast (t); };
    // list.js spanOf: where a group starts and the musical span it covers (on the grid)
    const auto spanOf = [this] (const juce::Array<juce::var>& a)
    {
        double s0 = 1e9, e0 = 0;
        for (auto& k : a)
        {
            s0 = std::min (s0, js::toNumber (k, "s"));
            e0 = std::max (e0, js::toNumber (k, "s") + model::clipLen (state.project(), k));
        }
        const double sp = e0 - s0, unit = snapOn ? static_cast<double> (snap) : 1.0;
        double span = std::max (1.0, sp);
        if (snapOn)
        {
            // core.js B.musSpan
            if (! (sp > 0))
                span = unit;
            else if (sp > 16)
                span = std::ceil (sp / 16 - 1e-6) * 16;
            else
            {
                double u = 16;
                while (u / 2 >= sp - 1e-6 && u / 2 >= unit - 1e-6)
                    u /= 2;
                span = u;
            }
        }
        return std::pair<double, double> { s0, span };
    };
    if (key == juce::KeyPress::escapeKey && ! selection.isEmpty())
    {
        selection.clear();
        repaint();
        return true;
    }
    if (! ctrl && (letter == '+' || letter == '=' || letter == '-' || letter == '_'))
    {
        zoomBy (letter == '+' || letter == '=' ? 1.3 : 1 / 1.3);
        return true;
    }
    if (ctrl && (letter == 'c' || letter == 'x'))
    {
        // list.js copyClips
        if (selection.isEmpty())
        {
            toast ("Select clips first: Ctrl-drag around them, or Ctrl-click each one");
            return true;
        }
        clipboard.clear();
        for (auto& k : selection)
            clipboard.add (js::deepCopy (k));
        std::tie (cbS0, cbSpan) = spanOf (selection);
        cbLast = -1;
        if (letter == 'x')
        {
            state.commit();
            for (auto& k : selection)
                clips->removeFirstMatchingValue (k);
            selection.clear();
            done();
        }
        toast ((letter == 'x' ? "Cut " : "Copied ") + nClips (clipboard.size()) + dot + "Ctrl+V pastes at the start marker");
        return true;
    }
    if (ctrl && letter == 'v')
    {
        // list.js pasteClips: at the start marker (click the ruler to move it); pasting again tiles forward
        juce::Array<juce::var> items;
        for (auto& c : clipboard)
            if (model::clipOk (state.project(), c))
                items.add (c);
        if (items.isEmpty())
        {
            toast ("Nothing to paste" + dot + "select clips and press Ctrl+C first");
            return true;
        }
        double at = js::toNumber (state.project(), "start") * 16;
        const bool there = at == cbS0 && std::all_of (items.begin(), items.end(), [clips] (const juce::var& c) {
            return std::any_of (clips->begin(), clips->end(), [&c] (const juce::var& k) {
                return js::looseEquals (js::get (k, "p"), js::get (c, "p")) && js::looseEquals (js::get (k, "a"), js::get (c, "a"))
                       && js::toNumber (k, "t") == js::toNumber (c, "t") && js::toNumber (k, "s") == js::toNumber (c, "s"); }); });
        if (at == cbLast || there)
            at = (cbLast >= 0 ? cbLast : cbS0) + cbSpan;
        state.commit();
        selection.clear();
        for (auto& c : items)
        {
            auto k = js::deepCopy (c);
            js::set (k, "s", js::toNumber (c, "s") + at - cbS0);
            clips->add (k);
            grow (k);
            selection.add (k);
        }
        cbLast = at;
        done();
        toast ("Pasted " + nClips (items.size()) + " at bar " + juce::String (std::round ((at / 16 + 1) * 100) / 100));
        return true;
    }
    if (selection.isEmpty())
    {
        // list.js: with nothing selected the arrows move the view (a bar or a track; Shift four times as far)
        const int code = key.getKeyCode();
        if (ctrl && letter == 'b')
        {
            toast ("Select clips to duplicate first");
            return true;
        }
        if (ctrl || key.getModifiers().isAltDown())
            return false;
        const double m = key.getModifiers().isShiftDown() ? 4 : 1;
        const auto* autos = js::get (state.project(), "autos").getArray();
        const double maxY = std::max (0.0, lanesTop() + (autos != nullptr ? autos->size() : 0) * AH - getHeight());
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
            scrollX = std::max (0.0, scrollX + (code == juce::KeyPress::rightKey ? 1 : -1) * barWidth() * m);
        else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
            scrollY = juce::jlimit (0.0, maxY, scrollY + (code == juce::KeyPress::downKey ? 1 : -1) * trackH * m);
        else
            return false;
        repaint();
        if (onViewChange)
            onViewChange();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        state.commit();
        const int n = selection.size();
        for (auto& k : selection)
            clips->removeFirstMatchingValue (k);
        selection.clear();
        done();
        toast ("Deleted " + nClips (n) + dot + "Ctrl+Z brings them back");
        return true;
    }
    if (ctrl && letter == 'b')
    {
        // list.js dupClips: right after the selection, by its musical span
        const double span = spanOf (selection).second;
        state.commit();
        juce::Array<juce::var> copies;
        for (auto& k : selection)
        {
            auto copy = js::deepCopy (k);
            js::set (copy, "s", js::toNumber (k, "s") + span);
            clips->add (copy);
            grow (copy);
            copies.add (copy);
        }
        selection = copies;
        done();
        toast ("Duplicated " + nClips (copies.size()) + " after the selection");
        return true;
    }
    {
        // list.js: arrows nudge the selection, a grid step (Shift four; Alt a single step) or a track
        const int code = key.getKeyCode();
        const bool h = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey, v = code == juce::KeyPress::upKey || code == juce::KeyPress::downKey;
        if (! ctrl && (h || v))
        {
            const double ds = h ? (code == juce::KeyPress::rightKey ? 1 : -1) * (snapOn && ! key.getModifiers().isAltDown() ? snap : 1) * (key.getModifiers().isShiftDown() ? 4 : 1) : 0;
            const double dt = v ? (code == juce::KeyPress::downKey ? 1 : -1) : 0;
            for (auto& k : selection)
                if (! (js::toNumber (k, "s") + ds >= 0 && js::toNumber (k, "t") + dt >= 0 && js::toNumber (k, "t") + dt < tracks()))
                {
                    toast ("The selection is already at the edge");
                    return true;
                }
            state.commit();
            for (auto& k : selection)
            {
                js::set (k, "s", js::toNumber (k, "s") + ds);
                js::set (k, "t", js::toNumber (k, "t") + dt);
                grow (k);
            }
            done();
            return true;
        }
    }
    return false;
    if (ctrl && (letter == 'c' || letter == 'x'))
    {
        clipboard.clear();
        for (auto& k : selection)
            clipboard.add (js::deepCopy (k));
        if (letter == 'c')
            return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey || (ctrl && letter == 'x'))
    {
        state.commit();
        for (auto& k : selection)
            clips->removeFirstMatchingValue (k);
        selection.clear();
        done();
        return true;
    }
    if (ctrl && letter == 'b')
    {
        // duplicate right after the selection, rounded up to the bar
        double a = 1e9, b = 0;
        for (auto& k : selection)
        {
            a = std::min (a, js::toNumber (k, "s"));
            b = std::max (b, js::toNumber (k, "s") + model::clipLen (state.project(), k));
        }
        const double shift = std::ceil ((b - a) / 16) * 16;
        state.commit();
        juce::Array<juce::var> copies;
        for (auto& k : selection)
        {
            auto copy = js::deepCopy (k);
            js::set (copy, "s", js::toNumber (k, "s") + shift);
            clips->add (copy);
            copies.add (copy);
        }
        selection = copies;
        done();
        return true;
    }
    return false;
}


// ---------------------------------------------------------------------------------------------
// the left column: a track's light turns it on or off, its name renames on double-click; a lane's x
// deletes the lane
void Playlist::headerDown (const juce::MouseEvent& e)
{
    auto& S = state.project();
    const double y = e.y + scrollY;
    if (y >= lanesTop())
    {
        const int i = static_cast<int> ((y - lanesTop()) / AH);
        auto* autos = js::get (S, "autos").getArray();
        if (autos == nullptr || i < 0 || i >= autos->size() || e.x < TLW - 24)
            return;
        const auto name = model::autoName (S, autos->getReference (i));
        state.commit();
        autos->remove (i);
        state.changed();
        if (onToast)
            onToast (name + " automation removed");
        return;
    }
    const int t = trackAt (e.y);
    auto* tr = js::get (S, "tracks").getArray();
    if (tr == nullptr || t < 0 || t >= tr->size() || e.x > 26)
        return;
    state.commit();
    auto track = tr->getReference (t);
    js::set (track, "mute", ! js::truthy (js::get (track, "mute")));
    state.changed();
    repaint();
}

void Playlist::mouseDoubleClick (const juce::MouseEvent& e)
{
    // list.js: double-click the ruler to clear the loop, a clip to open it
    if (e.x >= TLW && e.y < RU)
    {
        if (js::truthy (js::get (state.project(), "loop")))
        {
            state.commit();
            js::set (state.project(), "loop", juce::var());
            state.changed();
            repaint();
            if (onToast)
                onToast ("Loop cleared");
        }
        return;
    }
    if (e.x >= TLW && ! e.mods.isPopupMenu())
    {
        if (const int hit = clipAt (e.getPosition()); hit >= 0 && onOpenClip)
            if (auto* clips = js::get (state.project(), "clips").getArray())
                onOpenClip (clips->getReference (hit));
        return;
    }
    if (e.x >= TLW || e.y < RU || e.y + scrollY >= lanesTop())
        return;
    const int t = trackAt (e.y);
    auto* tr = js::get (state.project(), "tracks").getArray();
    if (tr == nullptr || t < 0 || t >= tr->size() || e.x <= 26)
        return;
    auto* w = new juce::AlertWindow ("Rename track", {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", js::get (tr->getReference (t), "name").toString());
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<Playlist> self (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([self, t, w] (int ok)
    {
        const auto name = w->getTextEditorContents ("name").trim().substring (0, 32);
        if (self == nullptr || ok != 1 || name.isEmpty())
            return;
        auto* tracks = js::get (self->state.project(), "tracks").getArray();
        if (tracks == nullptr || t >= tracks->size())
            return;
        self->state.commit();
        js::set (tracks->getReference (t), "name", name);
        self->state.changed();
        self->repaint();
    }), true);
}

// ---------------------------------------------------------------------------------------------
// automation lanes (list.js autoDown / autoMove): click adds a point, drag moves it, right-click
// deletes one (a lane keeps at least one)
int Playlist::pointAt (int i, juce::Point<int> p) const
{
    const auto* autos = js::get (state.project(), "autos").getArray();
    if (autos == nullptr || i < 0 || i >= autos->size())
        return -1;
    const auto* pts = js::get (autos->getReference (i), "pts").getArray();
    if (pts == nullptr)
        return -1;
    for (int j = 0; j < pts->size(); ++j)
    {
        const auto& q = pts->getReference (j);
        if (std::abs (TLW + js::toNumber (q, "s") * stepWidth() - scrollX - p.x) < 7 && std::abs (laneY (i, js::toNumber (q, "v")) - p.y) < 7)
            return j;
    }
    return -1;
}

void Playlist::laneDown (const juce::MouseEvent& e)
{
    auto& S = state.project();
    const int i = static_cast<int> ((e.y + scrollY - lanesTop()) / AH);
    auto* autos = js::get (S, "autos").getArray();
    if (autos == nullptr || i < 0 || i >= autos->size())
        return;
    auto* pts = js::get (autos->getReference (i), "pts").getArray();
    if (pts == nullptr)
        return;
    const int hit = pointAt (i, e.getPosition());
    if (e.mods.isPopupMenu())
    {
        if (hit >= 0 && pts->size() > 1)
        {
            state.commit();
            pts->remove (hit);
            state.changed();
            repaint();
        }
        return;
    }
    state.commit();
    juce::var pt;
    if (hit >= 0)
        pt = pts->getReference (hit);
    else
    {
        const double s = e.mods.isAltDown() ? std::round (stepAt (e.x) * 4) / 4 : std::max (0.0, std::round (stepAt (e.x)));
        pt = js::obj ({ { "s", s }, { "v", 0.0 } });
        pts->add (pt);
        std::stable_sort (pts->begin(), pts->end(), [] (const juce::var& p, const juce::var& q) { return js::toNumber (p, "s") < js::toNumber (q, "s"); });
    }
    laneDrag = { i, pt };
    laneMove (e);
}

void Playlist::laneMove (const juce::MouseEvent& e)
{
    auto& S = state.project();
    auto* autos = js::get (S, "autos").getArray();
    if (autos == nullptr || laneDrag.lane >= autos->size())
        return;
    const auto& a = autos->getReference (laneDrag.lane);
    auto* pts = js::get (a, "pts").getArray();
    const int j = pts->indexOf (laneDrag.point);
    if (j < 0)
        return;
    const double lo = j > 0 ? js::toNumber (pts->getReference (j - 1), "s") : 0.0;
    const double hi = j < pts->size() - 1 ? js::toNumber (pts->getReference (j + 1), "s") : js::toNumber (S, "bars") * 16;
    js::set (laneDrag.point, "s", juce::jlimit (lo, hi, e.mods.isAltDown() ? std::round (stepAt (e.x) * 4) / 4 : std::round (stepAt (e.x))));
    const double v = juce::jlimit (0.0, 1.0, 1 - (e.y + scrollY - lanesTop() - laneDrag.lane * AH - 6) / (AH - 12));
    js::set (laneDrag.point, "v", std::round (v * 1000) / 1000);
    const auto k = js::get (a, "k").toString();
    const auto [mn, mx] = model::paramRange (k);
    const double val = mn + v * (mx - mn);
    if (onHint)
        onHint (model::autoName (S, a) + " " + (k.startsWith ("eq") ? (val > 0 ? "+" : "") + juce::String (val, 1) + " dB" : juce::String (juce::roundToInt (val * 100)) + "%")
                + " at bar " + juce::String (js::toNumber (laneDrag.point, "s") / 16 + 1, 2));
    state.changed();
    repaint();
}

// ---------------------------------------------------------------------------------------------
char Playlist::lineAt (const juce::MouseEvent& e) const
{
    // list.js phKind. A moving line is hard to hit: in the ruler a press a little behind it still catches it, as far
    // as it travels in about a third of a second; on the clips only a little, so drawing while it plays isn't disturbed
    if (e.x < TLW || e.mods.isCommandDown() || e.mods.isShiftDown() || e.mods.isRightButtonDown() || e.mods.isMiddleButtonDown())
        return 0;
    const auto& S = state.project();
    const double sw = stepWidth(), x = e.x - TLW + scrollX;
    const bool inRuler = e.y < RU;
    if (lastPlayhead >= 0 && onSeek && js::get (S, "mode").toString() == "song")
    {
        const double lx = lastPlayhead * sw, lag = std::min (160.0, sw / model::stepSec (S) * .3);
        if (inRuler ? x >= lx - lag - 8 && x <= lx + 8 : x >= lx - std::min (16.0, lag) - 5 && x <= lx + 5)
            return 'p';
    }
    const double sx = js::toNumber (S, "start") * 16 * sw;
    return inRuler && x >= sx - 5 && x <= sx + 13 ? 's' : 0;
}

void Playlist::lineMove()
{
    auto& S = state.project();
    const double sn = line.alt || ! snapOn ? 1 : std::max (1, snap);
    const double at = std::max (0.0, std::round (stepAt (line.x) / sn) * sn);
    const auto place = [] (double s)
    {
        const int i = static_cast<int> (s);
        return "bar " + juce::String (i / 16 + 1) + ", beat " + juce::String (i % 16 / 4 + 1) + (i % 4 != 0 ? ", step " + juce::String (i % 4 + 1) : juce::String());
    };
    const juce::String alt = snapOn && ! line.alt ? " (hold Alt to ignore the snap)" : "";
    if (line.kind == 'p')
    {
        line.s = std::min (at, model::songLen (S) - 1.0);
        if (onHint)
            onHint ("Playhead at " + place (line.s) + ": let go to play from here" + alt);
    }
    else
    {
        line.s = std::min (at, (js::toNumber (S, "bars") - 1) * 16);
        js::set (S, "start", line.s / 16);
        if (onHint)
            onHint ("Start marker at " + place (line.s) + ": Play starts here" + alt);
    }
    repaint();
}

void Playlist::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        // B.pan: the middle button drags the view
        panFrom = e.position.toDouble();
        panScroll = { scrollX, scrollY };
        glide.stop();
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }
    auto& S = state.project();
    const auto pos = e.getPosition();
    drag = {};
    laneDrag = {};
    line = {};
    if (const char k = lineAt (e); k != 0)
    {
        line.kind = k;
        line.x0 = line.x = e.x;
        return;
    }
    if (pos.y < RU && pos.x >= TLW)
    {
        // the ruler: a click moves the start marker, a drag sets the loop range
        ruler = { true, false, false, pos.x };
        return;
    }
    if (pos.x < TLW)
        return headerDown (e);
    if (pos.y + scrollY >= lanesTop())
        return laneDown (e);
    const int t = trackAt (pos.y);
    if (t < 0 || t >= tracks())
        return;
    auto* clips = js::get (S, "clips").getArray();
    char edge = 0;
    const int hit = clipAt (pos, &edge);
    const auto hk = hit >= 0 ? clips->getReference (hit) : juce::var();
    prune();
    const bool mod = e.mods.isCommandDown();
    if (e.mods.isPopupMenu())
    {
        // right-click deletes (and keeps deleting what the mouse passes over)
        if (hit >= 0)
        {
            state.commit();
            clips->remove (hit);
            selection.removeFirstMatchingValue (hk);
            state.changed();
        }
        drag.erase = true;
        repaint();
        return;
    }
    if (tool == "slice" && ! mod)
    {
        if (hit >= 0)
        {
            const double sn = fineOf (e, hk);
            if (sliceAt (hk, std::round (stepAt (pos.x) / sn) * sn))
            {
                state.changed();
                if (onToast)
                    onToast ("Clip cut in two");
            }
        }
        return;
    }
    // box select: Ctrl-drag from anywhere, or drag on empty space with the Select tool or Shift;
    // Ctrl-click a clip adds or removes it
    if (mod || (hit < 0 && (e.mods.isShiftDown() || tool == "select")))
    {
        boxSelecting = true;
        boxAdd = e.mods.isShiftDown();
        boxMod = mod;
        boxMoved = false;
        boxHit = hk;
        boxPrev = selection;
        boxStart = boxEnd = pos;
        return;
    }
    state.commit();
    if (hit >= 0)
    {
        if (! isSelected (hk))
        {
            selection.clear();
            selection.add (hk);
        }
        // picking a clip: its pattern becomes the one painted with, a vocal clip's take shows in the studio
        if (js::truthy (js::get (hk, "a")))
        {
            if (onPickTake)
                onPickTake (js::get (hk, "a").toString());
        }
        else
            js::set (S, "cur", js::get (hk, "p"));
        if (! e.mods.isShiftDown() && edge != 0)
        {
            // dragging an edge trims every selected clip by the same amount
            drag.edge = edge;
            drag.prime = hk;
            for (auto& k : selection)
                drag.group.push_back ({ k, js::toNumber (k, "s"), model::clipLen (S, k), offOf (k), js::truthy (js::get (k, "a")) ? model::clipSec (S, k) : 0.0,
                                        static_cast<int> (js::toNumber (k, "t")) });
        }
        else
        {
            auto prime = hk;
            if (e.mods.isShiftDown())
            {
                // Shift-drag: the originals stay put and copies follow the mouse
                drag.orig = selection;
                juce::Array<juce::var> copies;
                for (auto& k : selection)
                {
                    auto c = js::deepCopy (k);
                    clips->add (c);
                    copies.add (c);
                    if (k.getDynamicObject() == hk.getDynamicObject())
                        prime = c;
                }
                selection = copies;
                if (onHint)
                    onHint ("Copying " + juce::String (selection.size()) + (selection.size() == 1 ? " clip" : " clips") + dot() + "drop the copy where you want it");
            }
            drag.prime = prime;
            for (auto& k : selection)
                drag.group.push_back ({ k, js::toNumber (k, "s"), 0, 0, 0, static_cast<int> (js::toNumber (k, "t")) });
            drag.off = stepAt (pos.x) - js::toNumber (prime, "s");
            drag.t0 = static_cast<int> (js::toNumber (prime, "t"));
        }
    }
    else
    {
        // place the current pattern on this track at the grid
        selection.clear();
        const double sn = snapOf (e);
        auto k = js::obj ({ { "t", static_cast<double> (t) }, { "s", std::max (0.0, std::floor (stepAt (pos.x) / sn) * sn) }, { "p", js::get (S, "cur") } });
        clips->add (k);
        grow (k);
        selection.add (k);
        drag.prime = k;
        drag.group.push_back ({ k, js::toNumber (k, "s"), 0, 0, 0, t });
        drag.off = stepAt (pos.x) - js::toNumber (k, "s");
        drag.t0 = t;
    }
    drag.active = true;
    state.changed();
    repaint();
}

void Playlist::itemDropped (const SourceDetails& d) { placePattern (d.description.toString().substring (4), d.localPosition); }

void Playlist::placePattern (const juce::String& id, juce::Point<int> pos)
{
    auto& S = state.project();
    if (! js::truthy (model::pat (S, id)))
        return;
    state.commit();
    const int t = std::clamp (trackAt (pos.y), 0, std::max (0, tracks() - 1));
    const double sn = juce::ModifierKeys::currentModifiers.isAltDown() || ! snapOn ? 1.0 : static_cast<double> (snap);
    auto k = js::obj ({ { "t", static_cast<double> (t) }, { "s", std::max (0.0, std::floor (std::max (0.0, stepAt (pos.x)) / sn) * sn) }, { "p", id } });
    js::get (S, "clips").getArray()->add (k);
    grow (k);
    js::set (S, "cur", id); // pickPattern
    state.changed();
    repaint();
}

void Playlist::boxSelect()
{
    const double s0 = stepAt (std::min (boxStart.x, boxEnd.x)), s1 = stepAt (std::max (boxStart.x, boxEnd.x));
    const int t0 = std::max (0, trackAt (std::min (boxStart.y, boxEnd.y))), t1 = std::min (tracks() - 1, trackAt (std::max (boxStart.y, boxEnd.y)));
    selection.clear();
    if (boxAdd)
        selection = boxPrev;
    if (auto* clips = js::get (state.project(), "clips").getArray())
        for (auto& k : *clips)
        {
            const int t = static_cast<int> (js::toNumber (k, "t"));
            const double s = js::toNumber (k, "s");
            if (model::clipOk (state.project(), k) && t >= t0 && t <= t1 && s < s1 && s + model::clipLen (state.project(), k) > s0 && ! isSelected (k))
                selection.add (k);
        }
}

void Playlist::mouseDrag (const juce::MouseEvent& e)
{
    if (panFrom.x >= 0)
    {
        const auto d = e.position.toDouble() - panFrom;
        const auto* autos = js::get (state.project(), "autos").getArray();
        const double content = lanesTop() + (autos != nullptr ? autos->size() : 0) * AH;
        scrollX = std::max (0.0, panScroll.x - d.x);
        scrollY = juce::jlimit (0.0, std::max (0.0, content - getHeight()), panScroll.y - d.y);
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        repaint();
        if (onViewChange)
            onViewChange();
        return;
    }
    if (line.kind != 0)
    {
        if (! line.moved && std::abs (e.x - line.x0) < 3)
            return;
        if (! line.moved)
        {
            if (line.kind == 'p' && isRecording && isRecording())
            {
                if (onToast)
                    onToast ("Stop recording before moving the playhead");
                line = {};
                drag = {};
                return;
            }
            line.moved = true;
            if (line.kind == 's')
                state.commit();
            else if (onHold)
                onHold();
        }
        line.x = e.x;
        line.alt = e.mods.isAltDown();
        lineMove();
        return;
    }
    auto& S = state.project();
    if (ruler.on)
    {
        if (std::abs (e.x - ruler.x0) > 5)
            ruler.moved = true;
        if (ruler.moved)
        {
            if (! ruler.committed)
            {
                state.commit();
                ruler.committed = true;
            }
            const double sn = snapOn ? std::max (4, snap) : 4;
            const double a = std::max (0.0, std::round (stepAt (std::min (ruler.x0, e.x)) / sn) * sn);
            const double b = std::max (a + sn, std::round (stepAt (std::max (ruler.x0, e.x)) / sn) * sn);
            js::set (S, "loop", js::obj ({ { "a", a }, { "b", b } }));
            state.changed();
            repaint();
        }
        return;
    }
    if (laneDrag.lane >= 0)
        return laneMove (e);
    if (boxSelecting)
    {
        boxEnd = e.getPosition();
        if (! boxMoved && boxStart.getDistanceFrom (boxEnd) < 4)
            return;
        boxMoved = true;
        boxSelect();
        repaint();
        return;
    }
    if (drag.erase)
    {
        if (const int h = clipAt (e.getPosition()); h >= 0)
        {
            auto* clips = js::get (S, "clips").getArray();
            selection.removeFirstMatchingValue (clips->getReference (h));
            clips->remove (h);
            state.changed();
            repaint();
        }
        return;
    }
    if (! drag.active || drag.group.empty())
        return;
    const auto pr = drag.prime;
    const double sn = fineOf (e, pr), sps = model::stepSec (S);
    const Item* P = nullptr;
    for (auto& o : drag.group)
        if (o.k.getDynamicObject() == pr.getDynamicObject())
            P = &o;
    if (P == nullptr)
        return;
    const bool many = drag.group.size() > 1;
    if (drag.edge == 'R')
    {
        const double d = std::round (stepAt (e.x) / sn) * sn - (P->s + P->len0);
        for (auto& o : drag.group)
        {
            auto k = o.k;
            if (js::truthy (js::get (k, "a")))
            {
                // a vocal clip can't run past the end of its take
                const auto t = model::take (S, js::get (k, "a"));
                js::set (k, "len", juce::jlimit (.05, std::max (.05, (js::truthy (t) ? js::toNumber (t, "dur") : o.sec0) - offOf (k)), (o.len0 + d) * sps));
            }
            else
                js::set (k, "len", std::max (sn == 1 ? 1.0 : std::min (sn, o.len0), o.len0 + d));
            grow (k);
        }
        if (onHint)
        {
            if (js::truthy (js::get (pr, "a")))
                onHint ((many ? juce::String (static_cast<int> (drag.group.size())) + " clips " : juce::String ("Vocal clip ")) + juce::String (model::clipSec (S, pr), 2) + " s");
            else
            {
                const auto pp = model::pat (S, js::get (pr, "p"));
                onHint ((many ? juce::String (static_cast<int> (drag.group.size())) + " clips " : juce::String ("Clip length ")) + juce::String (js::toNumber (pr, "len") / 16, 2) + " bars"
                        + (js::toNumber (pr, "len") > js::toNumber (pp, "len") ? dot() + "repeats the pattern" : juce::String()));
            }
        }
    }
    else if (drag.edge == 'L')
    {
        const double d0 = std::round (stepAt (e.x) / sn) * sn - P->s;
        for (auto& o : drag.group)
        {
            auto k = o.k;
            if (js::truthy (js::get (k, "a")))
            {
                // the start can move back only as far as the take's beginning
                const double d = juce::jlimit (-o.off0 / sps, (o.sec0 - .05) / sps, std::max (d0, -o.s));
                js::set (k, "s", o.s + d);
                js::set (k, "off", std::max (0.0, o.off0 + d * sps));
                js::set (k, "len", o.sec0 - d * sps);
                continue;
            }
            const auto p = model::pat (S, js::get (k, "p"));
            const double plen = std::max (1.0, js::toNumber (p, "len"));
            const double ns = juce::jlimit (0.0, o.s + o.len0 - 1, o.s + d0), d = ns - o.s;
            js::set (k, "s", ns);
            js::set (k, "len", o.len0 - d);
            js::set (k, "off", std::fmod (std::fmod (o.off0 + d, plen) + plen, plen));
        }
        if (onHint)
            onHint ((many ? juce::String (static_cast<int> (drag.group.size())) + " clips start" : juce::String ("Clip start")) + " bar " + juce::String (js::toNumber (pr, "s") / 16 + 1, 2));
    }
    else
    {
        double ds = std::max (0.0, std::round ((stepAt (e.x) - drag.off) / sn) * sn) - P->s;
        double minS = 1e18;
        int minT = 1 << 30, maxT = -1;
        for (auto& o : drag.group)
        {
            minS = std::min (minS, o.s);
            minT = std::min (minT, o.t);
            maxT = std::max (maxT, o.t);
        }
        ds = std::max (ds, -minS);
        const int n = tracks();
        const int dt = juce::jlimit (-minT, n - 1 - maxT, juce::jlimit (0, n - 1, trackAt (e.y)) - drag.t0);
        if (ds == drag.ds && dt == drag.dt)
            return;
        drag.ds = ds;
        drag.dt = dt;
        for (auto& o : drag.group)
        {
            js::set (o.k, "s", o.s + ds);
            js::set (o.k, "t", static_cast<double> (o.t + dt));
            grow (o.k);
        }
        if ((many || ! drag.orig.isEmpty()) && onHint)
            onHint ((drag.orig.isEmpty() ? "Moving " : "Copying ") + juce::String (static_cast<int> (drag.group.size())) + (many ? " clips" : " clip") + dot() + "bar "
                    + juce::String (js::toNumber (pr, "s") / 16 + 1, 2) + (dt != 0 ? dot() + (dt > 0 ? "+" : "") + juce::String (dt) + (std::abs (dt) == 1 ? " track" : " tracks") : juce::String()));
    }
    state.changed();
    repaint();
}

void Playlist::mouseUp (const juce::MouseEvent&)
{
    if (panFrom.x >= 0)
    {
        panFrom = { -1, -1 };
        setMouseCursor (juce::MouseCursor::NormalCursor);
        glide.scrollBy = [this] (double dx, double dy)
        {
            const auto* autos = js::get (state.project(), "autos").getArray();
            const double content = lanesTop() + (autos != nullptr ? autos->size() : 0) * AH;
            scrollX = std::max (0.0, scrollX + dx);
            scrollY = juce::jlimit (0.0, std::max (0.0, content - getHeight()), scrollY + dy);
            repaint();
            if (onViewChange)
                onViewChange();
        };
        glide.release (juce::Time::getMillisecondCounterHiRes());
        return;
    }
    if (line.kind != 0)
    {
        const auto l = line;
        line = {};
        if (l.moved && l.kind == 'p')
        {
            lastPlayhead = settleStep = l.s;
            settleUntil = juce::Time::getMillisecondCounter() + 500;
            if (onSeek)
                onSeek (l.s);
        }
        else if (l.moved)
            state.changed();
        if (onHint)
            onHint ({});
        repaint();
        return;
    }
    auto& S = state.project();
    if (ruler.on)
    {
        const auto r = ruler;
        ruler = {};
        if (! r.moved)
        {
            state.commit();
            js::set (S, "start", juce::jlimit (0.0, std::max (0.0, js::toNumber (S, "bars") - 1), std::floor (stepAt (r.x0) / 16)));
            state.changed();
        }
        repaint();
        return;
    }
    if (laneDrag.lane >= 0)
    {
        laneDrag = {};
        return;
    }
    if (boxSelecting)
    {
        boxSelecting = false;
        if (! boxMoved)
        {
            if (boxMod && js::truthy (boxHit))
            {
                selection = boxPrev;
                if (isSelected (boxHit))
                    selection.removeFirstMatchingValue (boxHit);
                else
                    selection.add (boxHit);
            }
            else if (! boxAdd)
                selection.clear();
        }
        repaint();
        return;
    }
    if (drag.active)
    {
        // a Shift-click without moving makes no copy
        if (! drag.orig.isEmpty() && drag.ds == 0 && drag.dt == 0)
        {
            if (auto* clips = js::get (S, "clips").getArray())
                for (auto& o : drag.group)
                    clips->removeFirstMatchingValue (o.k);
            selection = drag.orig;
        }
        else
            for (auto& o : drag.group)
                tidy (o.k);
        state.changed();
    }
    drag = {};
    repaint();
}

void Playlist::mouseMove (const juce::MouseEvent& e)
{
    const bool lanesArea = e.y + scrollY >= lanesTop() && e.x >= TLW;
    double cut = -1;
    if (const char k = lineAt (e); k != 0)
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        if (onHint)
            onHint (k == 'p' ? "The playhead: drag it to play from somewhere else" : "The start marker: drag it to where Play should start");
    }
    else if (e.y < RU)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        if (onHint)
            onHint ("Click the ruler to move the start marker; drag across it to loop that part in Song mode");
    }
    else if (e.x < TLW)
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        if (onHint)
            onHint (e.y + scrollY < lanesTop() ? juce::String ("A track: click its light to mute it, double-click its name to rename it") : juce::String());
    }
    else if (lanesArea)
    {
        const int i = static_cast<int> ((e.y + scrollY - lanesTop()) / AH);
        setMouseCursor (pointAt (i, e.getPosition()) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
        if (onHint)
            onHint ("Automation lane: click to add points, drag to move them, right-click a point to delete it. It plays in Song mode.");
    }
    else
    {
        char edge = 0;
        const int hit = clipAt (e.getPosition(), &edge);
        const auto* clips = js::get (state.project(), "clips").getArray();
        if (const auto now = hit >= 0 ? clips->getReference (hit) : juce::var(); ! (now == hoverClip))
        {
            if (js::truthy (hoverClip))
                repaint (clipRect (hoverClip).toNearestInt().expanded (2));
            hoverClip = now;
            if (js::truthy (hoverClip))
                repaint (clipRect (hoverClip).toNearestInt().expanded (2));
        }
        if (tool == "slice")
        {
            if (hit >= 0)
            {
                const double sn = fineOf (e, clips->getReference (hit));
                cut = std::round (stepAt (e.x) / sn) * sn;
            }
            setMouseCursor (hit >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        }
        else
            setMouseCursor (hit >= 0 ? (edge != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                     : tool == "select" ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CopyingCursor);
        if (onHint)
            onHint (tool == "slice" ? juce::String ("Slice (C): click a clip to cut it in two")
                  : tool == "select" ? juce::String ("Select (E): drag a box around clips, then move, copy or delete them together")
                                     : juce::String ("Click to place the current pattern, drag to move (Shift: a copy), drag an edge to trim or repeat, right-click to delete. Alt ignores the grid."));
    }
    if (cut != cutAt)
    {
        cutAt = cut;
        repaint();
    }
}

void Playlist::mouseExit (const juce::MouseEvent&)
{
    if (js::truthy (hoverClip))
        repaint (clipRect (hoverClip).toNearestInt().expanded (2));
    hoverClip = juce::var();
    if (cutAt >= 0)
    {
        cutAt = -1;
        repaint();
    }
}

void Playlist::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double d = w.deltaY * 120;
    if (e.mods.isCtrlDown())
    {
        const double s = stepAt (e.x);
        zoom = juce::jlimit (.125, 8.0, zoom * (d > 0 ? 1.15 : 1 / 1.15));
        scrollX = std::max (0.0, s * stepWidth() - (e.x - TLW));
    }
    else if (e.mods.isAltDown())
        trackH = juce::jlimit (28, 140, trackH + (d > 0 ? 4 : -4));
    else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        scrollX = std::max (0.0, scrollX - (e.mods.isShiftDown() ? d : w.deltaX * 120));
    else
    {
        const auto* autos = js::get (state.project(), "autos").getArray();
        const double content = lanesTop() + (autos != nullptr ? autos->size() : 0) * AH;
        scrollY = juce::jlimit (0.0, std::max (0.0, content - getHeight()), scrollY - d);
    }
    repaint();
    if (onViewChange)
        onViewChange();
}
} // namespace bb::ui
