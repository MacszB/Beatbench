#include "ui/PianoRoll.h"

#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Portamento.h"
#include "model/Project.h"

#include <map>

namespace bb::ui
{
namespace
{
bool isBlack (int n) { const int k = ((n % 12) + 12) % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
juce::String noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1); // middle C (60) = C4, the octave setting's default
}
double q8 (double v) { return std::round (v / PianoRoll::FREE) * PianoRoll::FREE; }
// core.js B.musSpan (a step grid): a span rounded up to 1, 2, 4, 8 or 16 steps, then whole bars
double musSpan (double span)
{
    if (! (span > 0))
        return 1;
    if (span > 16)
        return std::ceil (span / 16 - 1e-6) * 16;
    double u = 16;
    while (u / 2 >= span - 1e-6 && u / 2 >= 1 - 1e-6)
        u /= 2;
    return u;
}
} // namespace

PianoRoll::PianoRoll (model::ProjectState& st) : state (st)
{
    layer = LayerCache::on (*this, [this] (juce::Graphics& g) { paintPlayhead (g); });
    toolsButton.setTooltip ("Tools: quantize, humanize, legato, strum, octave up or down (the selected notes, or all of them)");
    toolsButton.onClick = [this] { showTools(); };
    addAndMakeVisible (toolsButton);
    glideButton.setTooltip ("Glide: one note at a time, each sliding into the next when they touch or overlap");
    glideButton.onClick = [this] { showGlide(); };
    addAndMakeVisible (glideButton);
    keyButton.setTooltip ("Key: the song's key and scale. Its rows are lit, so you can see which notes fit");
    keyButton.onClick = [this] { showKey(); };
    addAndMakeVisible (keyButton);
}

void PianoRoll::showKey()
{
    auto& S = state.project();
    const auto now = js::get (S, "scale").toString();
    const bool on = model::scaleSteps (now) != nullptr;
    const int root = static_cast<int> (js::toNumber (S, "key")) % 12;
    static const char* flats[] = { "", "Db", "", "Eb", "", "", "Gb", "", "Ab", "", "Bb", "" };
    const auto set = [this] (int key, const juce::String& scale)
    {
        state.commit();
        if (scale != "off")
            js::set (state.project(), "key", key);
        js::set (state.project(), "scale", scale);
        state.changed();
        repaint();
    };
    juce::PopupMenu m;
    m.addSectionHeader ("The song's key: notes in it are lit");
    m.addItem ("Off", true, ! on, [set] { set (0, "off"); });
    for (auto& s : model::scaleNames())
    {
        juce::PopupMenu keys;
        for (int k = 0; k < 12; ++k)
        {
            const juce::String flat (flats[k]);
            keys.addItem (model::noteNames()[static_cast<size_t> (k)] + (flat.isEmpty() ? juce::String() : " / " + flat) + " " + s, true, on && now == s && k == root, [set, k, s] { set (k, s); });
        }
        m.addSubMenu (s.substring (0, 1).toUpperCase() + s.substring (1), keys, true, juce::Image(), on && now == s);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keyButton));
}

std::vector<juce::Rectangle<int>> PianoRoll::spotsFor (const juce::String& id, bool reveal)
{
    if (id == "roll-key" || id == "roll-scale")
        return { keyButton.getBounds() };
    if (id == "roll-tools")
        return { toolsButton.getBounds() };
    if (id == "roll-glide")
        return glideButton.isVisible() ? std::vector<juce::Rectangle<int>> { glideButton.getBounds() } : std::vector<juce::Rectangle<int>>();
    if (id == "roll-grid" || id == "roll-notes")
        return { gridArea() };
    if (id == "roll-velocity")
        return { velArea() };
    if (! id.startsWith ("roll-notes:"))
        return {};
    std::vector<juce::Rectangle<int>> out;
    const auto list = juce::StringArray::fromTokens (id.fromFirstOccurrenceOf (":", false, false), ";", {});
    if (reveal)
    {
        double lo = 200, hi = 0;
        for (auto& n : list)
        {
            lo = std::min (lo, n.getDoubleValue());
            hi = std::max (hi, n.getDoubleValue());
        }
        scrollX = 0;
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), (HI - (lo + hi) / 2) * rowH - gridArea().getHeight() / 2.0);
        repaint();
    }
    for (auto& n : list)
    {
        const auto v = juce::StringArray::fromTokens (n, ",", {});
        if (v.size() < 3)
            continue;
        const double w = stepWidth();
        const auto r = juce::Rectangle<double> (KW + v[1].getDoubleValue() * w - scrollX, (HI - v[0].getDoubleValue()) * rowH - scrollY, v[2].getDoubleValue() * w, rowH).toNearestInt().getIntersection (gridArea());
        if (! r.isEmpty())
            out.push_back (r.reduced (1, 0));
    }
    return out.empty() ? std::vector<juce::Rectangle<int>> { gridArea() } : out;
}

void PianoRoll::setGlide (const juce::String& key, const juce::var& value)
{
    auto ch = channel();
    if (! js::truthy (ch))
        return;
    state.commit();
    js::set (ch, key, value);
    state.changed();
    repaint();
}

void PianoRoll::showGlide()
{
    const auto ch = channel();
    if (! model::canGlide (ch))
        return;
    const double now = model::glideOf (ch);
    juce::PopupMenu m;
    m.addSectionHeader ("Notes that touch or overlap slide into each other");
    m.addItem ("Off", true, now <= 0, [this] { setGlide ("glide", 0.0); });
    bool listed = now <= 0;
    for (int ms : { 30, 60, 100, 150, 220, 350, 500 })
    {
        const bool on = std::abs (now * 1000 - ms) < 1;
        listed = listed || on;
        m.addItem (juce::String (ms) + " ms" + (ms == 30 ? " (quick)" : ms == 100 ? " (a singing lead)" : ms == 500 ? " (slow)" : ""), true, on, [this, ms] { setGlide ("glide", model::glideKnob (ms / 1000.0)); });
    }
    if (! listed)
        m.addItem (juce::String (juce::roundToInt (now * 1000)) + " ms (the Glide knob)", true, true, [] {});
    m.addSeparator();
    const bool leg = model::glideLegato (ch), always = model::glideAlways (ch);
    m.addItem ("Legato: one long sound through connected notes", now > 0, leg, [this, leg] { setGlide ("glideLeg", ! leg); });
    m.addItem ("Always: slide across gaps too", now > 0, always, [this, always] { setGlide ("glideAlways", ! always); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&glideButton));
}

void PianoRoll::applyTool (const std::function<void (juce::Array<juce::var>&, double)>& fn, const juce::String& done)
{
    // roll.js tools: the selected notes, or every note when none is selected; one undo step
    auto* ns = notes().getArray();
    if (ns == nullptr)
        return;
    pruneSelection();
    juce::Array<juce::var> target = selection.isEmpty() ? *ns : selection;
    if (target.isEmpty())
    {
        if (onToast)
            onToast ("No notes to change");
        return;
    }
    state.commit();
    fn (target, js::toNumber (model::curPat (state.project()), "len"));
    state.changed();
    repaint();
    if (done.isNotEmpty() && onToast)
        onToast (done);
}

void PianoRoll::showTools()
{
    juce::PopupMenu m;
    const double sz = 1; // the snap size (a step)
    pruneSelection();
    m.addSectionHeader (selection.isEmpty() ? juce::String ("All notes in this pattern")
                                            : juce::String (selection.size()) + " selected note" + (selection.size() == 1 ? "" : "s"));
    m.addItem ("Quantize starts (Ctrl+Q)", [this, sz] { applyTool ([sz] (auto& t, double len) {
        for (auto& n : t) js::set (n, "s", q8 (juce::jlimit (0.0, len - std::min (js::toNumber (n, "l"), len), std::round (js::toNumber (n, "s") / sz) * sz))); }, "Starts quantized"); });
    m.addItem ("Quantize starts and lengths", [this, sz] { applyTool ([sz] (auto& t, double len) {
        for (auto& n : t)
        {
            const double s = q8 (juce::jlimit (0.0, len - sz, std::round (js::toNumber (n, "s") / sz) * sz));
            double l = std::round (js::toNumber (n, "l") / sz) * sz;
            js::set (n, "s", s);
            js::set (n, "l", q8 (juce::jlimit (sz, len - s, l == 0 ? sz : l)));
        } }, "Quantized"); });
    m.addItem ("Humanize timing and velocity", [this] { applyTool ([] (auto& t, double len) {
        juce::Random r;
        for (auto& n : t)
        {
            const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
            js::set (n, "v", juce::jlimit (.1, 1.0, std::round (v * (.82 + r.nextDouble() * .3) * 100) / 100));
            js::set (n, "s", q8 (juce::jlimit (0.0, len - js::toNumber (n, "l"), js::toNumber (n, "s") + (r.nextDouble() - .5) * .3)));
        } }, "Humanized"); });
    m.addItem ("Legato (stretch to the next note)", [this] { applyTool ([this] (auto& t, double len) {
        std::vector<double> starts;
        for (auto& n : *notes().getArray()) starts.push_back (js::toNumber (n, "s"));
        std::sort (starts.begin(), starts.end());
        for (auto& n : t)
        {
            const double s = js::toNumber (n, "s");
            double next = len;
            for (auto x : starts) if (x > s + FREE / 2) { next = x; break; }
            js::set (n, "l", q8 (next - s));
        } }, "Legato"); });
    m.addItem ("Chop into step pieces", [this, sz] { applyTool ([this, sz] (auto& t, double) {
        juce::Array<juce::var> add;
        for (auto& n : t)
        {
            const double l = js::toNumber (n, "l");
            if (l <= sz + FREE / 2)
                continue;
            const double end = js::toNumber (n, "s") + l;
            js::set (n, "l", sz);
            for (double s = js::toNumber (n, "s") + sz; s < end - FREE / 2; s += sz)
            {
                auto c = js::deepCopy (n);
                js::set (c, "s", q8 (s));
                js::set (c, "l", q8 (std::min (sz, end - s)));
                add.add (c);
            }
        }
        notes().getArray()->addArray (add); }, "Chopped"); });
    m.addItem ("Strum chords", [this] { applyTool ([] (auto& t, double) {
        std::map<double, std::vector<juce::var>> by;
        for (auto& n : t) by[js::toNumber (n, "s")].push_back (n);
        for (auto& [s, g] : by)
        {
            std::sort (g.begin(), g.end(), [] (auto& a, auto& b) { return js::toNumber (a, "p") < js::toNumber (b, "p"); });
            for (size_t i = 0; i < g.size(); ++i)
            {
                const double d = static_cast<double> (i) * .25, l = js::toNumber (g[i], "l");
                if (l > d + FREE) { js::set (g[i], "s", q8 (s + d)); js::set (g[i], "l", q8 (l - d)); }
            }
        } }, "Strummed"); });
    m.addItem ("Octave up", [this] { applyTool ([] (auto& t, double) {
        for (auto& n : t) if (js::toNumber (n, "p") + 12 > HI) return;
        for (auto& n : t) js::set (n, "p", js::toNumber (n, "p") + 12); }, "Up an octave"); });
    m.addItem ("Octave down", [this] { applyTool ([] (auto& t, double) {
        for (auto& n : t) if (js::toNumber (n, "p") - 12 < LO) return;
        for (auto& n : t) js::set (n, "p", js::toNumber (n, "p") - 12); }, "Down an octave"); });
    // roll.js: the keys' actions are in the menu too
    const auto press = [this] (juce::juce_wchar c, bool ctrl)
    {
        return [this, c, ctrl] { handleKey (juce::KeyPress (c, ctrl ? juce::ModifierKeys::commandModifier : juce::ModifierKeys(), c), c); };
    };
    m.addSeparator();
    m.addItem ("Select all (Ctrl+A)", press ('a', true));
    m.addItem ("Deselect (Ctrl+D)", press ('d', true));
    m.addItem ("Copy (Ctrl+C)", press ('c', true));
    m.addItem ("Cut (Ctrl+X)", press ('x', true));
    m.addItem ("Paste (Ctrl+V)", press ('v', true));
    m.addItem ("Duplicate after itself (Ctrl+B)", press ('b', true));
    m.addSeparator();
    m.addItem ("Import MIDI notes into this channel...", onImportMidi != nullptr, false, [this] { if (onImportMidi) onImportMidi(); });
    m.addSeparator();
    m.addItem ("Delete all notes of this channel", [this]
    {
        auto* ns = notes().getArray();
        if (ns == nullptr || ns->isEmpty())
            return;
        state.commit();
        ns->clear();
        selection.clear();
        state.changed();
        repaint();
        if (onToast)
            onToast ("Notes cleared" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "Ctrl+Z brings them back");
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolsButton));
}

void PianoRoll::refresh()
{
    glideButton.setVisible (model::canGlide (channel()));
    glideButton.setToggleState (model::glideOf (channel()) > 0, juce::dontSendNotification);
    {
        // the key on its button ("F min")
        const auto sc = js::get (state.project(), "scale").toString();
        const bool on = model::scaleSteps (sc) != nullptr;
        keyButton.setToggleState (on, juce::dontSendNotification);
        keyButton.setButtonText (on ? model::noteNames()[static_cast<size_t> (static_cast<int> (js::toNumber (state.project(), "key")) % 12)] + " " + (sc.startsWith ("major") ? "maj" : sc.contains ("minor") ? "min" : sc.substring (0, 3)) : juce::String ("Key"));
    }
    // a different channel or pattern: scroll so its notes (or middle C) are in the middle
    const auto key = js::get (state.project(), "sel").toString() + "|" + js::get (state.project(), "cur").toString();
    if (key != shownKey && getHeight() > 0)
    {
        shownKey = key;
        double lo = 60, hi = 60;
        bool any = false;
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
            {
                const double p = js::toNumber (n, "p");
                lo = any ? std::min (lo, p) : p;
                hi = any ? std::max (hi, p) : p;
                any = true;
            }
        const double mid = (lo + hi) / 2;
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())),
                                (HI - mid) * rowH - gridArea().getHeight() / 2.0);
    }
    repaint();
}

juce::var PianoRoll::channel() const { return model::chan (state.project(), js::get (state.project(), "sel")); }

juce::var PianoRoll::notes() const
{
    const auto ch = channel();
    if (! js::truthy (ch))
        return {};
    return js::get (model::cell (model::curPat (state.project()), js::get (ch, "id").toString()), "notes");
}

double PianoRoll::stepWidth() const
{
    const double len = js::toNumber (model::curPat (state.project()), "len");
    const double base = std::max (14.0, std::floor ((gridArea().getWidth() - 6) / std::max (1.0, len)));
    return juce::jlimit (4.0, 240.0, base * zoom);
}

int PianoRoll::noteAt (juce::Point<int> p) const
{
    const auto* ns = notes().getArray();
    if (ns == nullptr || ! gridArea().contains (p))
        return -1;
    const double s = stepAt (p.x);
    const int pitch = pitchAt (p.y);
    for (int i = ns->size(); --i >= 0;) // the topmost (last drawn) wins
    {
        const auto& n = ns->getReference (i);
        if (static_cast<int> (js::toNumber (n, "p")) == pitch && s >= js::toNumber (n, "s") && s < js::toNumber (n, "s") + js::toNumber (n, "l"))
            return i;
    }
    return -1;
}

void PianoRoll::setPlayPos (bool playing, double songPos, bool follow)
{
    if (phHeld >= 0)
        return; // (held: it shows where the mouse is)
    const double l = playing ? model::localPos (state.project(), songPos) : -1;
    songAtPlay = songPos;
    if (l == playPos)
        return;
    const auto area = gridArea();
    const auto column = [&] (double pos) { return juce::Rectangle<int> (static_cast<int> (KW + pos * stepWidth() - scrollX) - 2, 0, 6, getHeight()); };
    if (playPos >= 0)
        layer->moved (column (playPos));
    playPos = l;
    if (playPos < 0)
        return;
    const double x = playPos * stepWidth();
    if (follow && ! isMouseButtonDown() && (x < scrollX || x > scrollX + area.getWidth() - 30))
    {
        scrollX = std::max (0.0, x - 30);
        repaint();
        return;
    }
    layer->moved (column (playPos));
}

void PianoRoll::paintPlayhead (juce::Graphics& g) // (on top of the finished picture)
{
    const auto area = gridArea();
    if (playPos < 0 || ! g.reduceClipRegion (area))
        return;
    g.setColour (juce::Colours::white.withAlpha (.9f));
    g.fillRect (static_cast<float> (KW + playPos * stepWidth() - scrollX), static_cast<float> (area.getY()), 1.5f, static_cast<float> (area.getHeight()));
}

void PianoRoll::paint (juce::Graphics& g)
{
    const auto area = gridArea();
    const auto p = model::curPat (state.project());
    const double len = js::toNumber (p, "len"), SW = stepWidth();
    const auto ch = channel();

    // keys
    g.saveState();
    g.reduceClipRegion (getLocalBounds().withWidth (KW).withTrimmedBottom (VH));
    for (int n = HI; n >= LO; --n)
    {
        const int y = static_cast<int> ((HI - n) * rowH - scrollY);
        if (y > area.getBottom() || y + rowH < 0 || ! g.clipRegionIntersects ({ 0, y, getWidth(), rowH }))
            continue;
        // ivory shaded towards the player (left to right), black keys raised with a lit edge
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc9ced6), 0, 0, juce::Colour (0xffe6e9ee), static_cast<float> (KW), 0, false));
        g.fillRect (0, y, KW, rowH);
        if (isBlack (n))
        {
            const auto bk = juce::Rectangle<float> (0, static_cast<float> (y + 1), KW * .62f, static_cast<float> (rowH - 2));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff11141a), 0, 0, juce::Colour (0xff2a2f38), bk.getRight(), 0, false));
            g.fillRoundedRectangle (bk, 3);
            g.setColour (juce::Colours::white.withAlpha (.12f));
            g.fillRect (bk.getRight() - 4, bk.getY() + 2, 1.5f, bk.getHeight() - 4);
        }
        g.setColour (juce::Colour (0xffa4abb7));
        g.fillRect (0, y + rowH - 1, KW, 1);
        if (n % 12 == 0)
        {
            g.setColour (juce::Colour (0xff4a5160));
            g.setFont (font (Face::interSemiBold, 12));
            g.drawText (noteName (n), KW - 30, y, 28, rowH, juce::Justification::centredRight, false);
        }
    }
    g.restoreState();

    // grid background: rows, then step lines (bar, beat, step)
    g.saveState();
    g.reduceClipRegion (area);
    g.setColour (juce::Colour (0xff191c22));
    g.fillRect (area);
    const auto* scaleRows = model::scaleSteps (js::get (state.project(), "scale").toString());
    const int keyRoot = static_cast<int> (js::toNumber (state.project(), "key")) % 12;
    for (int n = HI; n >= LO; --n)
    {
        const int y = static_cast<int> ((HI - n) * rowH - scrollY);
        if (y > area.getBottom() || y + rowH < 0 || ! g.clipRegionIntersects ({ 0, y, getWidth(), rowH }))
            continue;
        g.setColour (isBlack (n) ? juce::Colour (0xff20242c) : juce::Colour (0xff282d36));
        if (scaleRows != nullptr)
        {
            // roll.js: with a key set its rows are lit (the root the most) and the others are dark
            const int d = ((n - keyRoot) % 12 + 12) % 12;
            const bool in = std::find (scaleRows->begin(), scaleRows->end(), d) != scaleRows->end();
            g.setColour (d == 0 ? juce::Colour (0xff2f4848) : in ? juce::Colour (0xff2a323b) : juce::Colour (0xff1b1e24));
        }
        g.fillRect (area.getX(), y, area.getWidth(), rowH);
        g.setColour (n % 12 == 0 ? juce::Colour (0xff3a4253) : juce::Colour (0xff1a1d23));
        g.fillRect (area.getX(), y + rowH - 1, area.getWidth(), 1);
    }
    for (int s = 0; s <= static_cast<int> (len); ++s)
    {
        const int x = static_cast<int> (KW + s * SW - scrollX);
        g.setColour (s % 16 == 0 ? juce::Colour (0xff5d6679) : s % 4 == 0 ? juce::Colour (0xff3b4252) : juce::Colour (0xff2a2f39));
        g.fillRect (x, area.getY(), 1, area.getHeight());
    }
    const auto drawNote = [&] (const juce::var& n, juce::Colour c, bool ghost)
    {
        const float x = static_cast<float> (KW + js::toNumber (n, "s") * SW - scrollX);
        const float y = static_cast<float> ((HI - js::toNumber (n, "p")) * rowH - scrollY);
        const float w = static_cast<float> (std::max (3.0, js::toNumber (n, "l") * SW));
        if (! g.clipRegionIntersects (juce::Rectangle<float> (x, y, w, static_cast<float> (rowH)).getSmallestIntegerContainer().expanded (2)))
            return;
        if (ghost)
        {
            g.setColour (juce::Colours::white.withAlpha (.07f));
            g.fillRoundedRectangle (x + 1, y + 1, w - 2, static_cast<float> (rowH - 2), 4);
            return;
        }
        const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
        const bool sel = isSelected (n);
        auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
        const auto body = (sel && lf != nullptr ? lf->accent() : c).withAlpha (static_cast<float> (.55 + .45 * v));
        g.setGradientFill (juce::ColourGradient (body.brighter (.12f), 0, y, body, 0, y + rowH, false));
        g.fillRoundedRectangle (x + 1, y + 1, w - 2, static_cast<float> (rowH - 2), 4);
        g.setColour (body.darker (.55f)); // (an edge: notes side by side stay apart)
        g.drawRoundedRectangle (x + 1.5f, y + 1.5f, w - 3, static_cast<float> (rowH - 3), 4, 1);
        if (sel) // selected notes turn the accent colour with a light outline (roll.js)
        {
            g.setColour (juce::Colour (0xffe9fffa));
            g.drawRoundedRectangle (x + 1.5f, y + 1.5f, w - 3, static_cast<float> (rowH - 3), 4, 1.5f);
        }
        g.setColour (juce::Colours::white.withAlpha (.28f));
        g.fillRect (x + 4, y + 2, std::max (0.0f, w - 8), 1.0f);
        if (w > 12)
        {
            g.setColour (juce::Colours::black.withAlpha (.35f));
            g.fillRect (x + w - 6, y + 4, 2.0f, static_cast<float> (rowH - 8));
        }
        if (w > 36)
        {
            g.setColour (juce::Colour (0xd910131a));
            g.setFont (font (Face::interSemiBold, 13));
            g.drawText (noteName (static_cast<int> (js::toNumber (n, "p"))), juce::Rectangle<float> (x + 6, y, w - 8, static_cast<float> (rowH)), juce::Justification::centredLeft, false);
        }
    };
    if (js::truthy (ch))
    {
        // the other channels' notes, faintly
        if (auto* chans = js::get (state.project(), "channels").getArray())
            for (auto& o : *chans)
                if (! js::looseEquals (js::get (o, "id"), js::get (ch, "id")))
                    if (auto* ns = js::get (js::get (js::get (p, "data"), js::get (o, "id").toString()), "notes").getArray())
                        for (auto& n : *ns)
                            drawNote (n, {}, true);
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
                drawNote (n, hex (js::get (ch, "color").toString()), false);
        if (const double seconds = model::glideOf (ch); seconds > 0 && notes().getArray() != nullptr)
        {
            // the pitch's way from note to note, as it is heard
            const model::GlideLine line (*notes().getArray(), len);
            const double steps = seconds / model::stepSec (state.project());
            juce::Path path;
            const auto X = [&] (double s) { return static_cast<float> (KW + s * SW - scrollX); };
            const auto Y = [&] (double pitch) { return static_cast<float> ((HI - pitch + .5) * rowH - scrollY); };
            const auto slide = [&] (double at, double from, double to, double until)
            {
                path.startNewSubPath (X (at), Y (from));
                path.lineTo (X (at + model::glideWithin (steps, until - at)), Y (to));
            };
            double was = 0;
            bool any = false;
            for (auto& n : line.line())
            {
                const auto f = line.from (n.s, n.p);
                const double end = f.returns.empty() ? f.until : f.returns.front().at;
                if (f.connected || (any && model::glideAlways (ch)))
                    slide (n.s, f.connected ? f.before : was, n.p, end);
                was = n.p;
                any = true;
                for (size_t i = 0; i < f.returns.size(); ++i)
                {
                    slide (f.returns[i].at, was, f.returns[i].pitch, i + 1 < f.returns.size() ? f.returns[i + 1].at : f.until);
                    was = f.returns[i].pitch;
                }
            }
            g.setColour (juce::Colour (0xff10131a).withAlpha (.7f));
            g.strokePath (path, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (juce::Colours::white.withAlpha (.92f));
            g.strokePath (path, juce::PathStrokeType (2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (hoverNote >= 0 && hoverNote < notes().size())
        {
            // what a drag takes hold of: the note, with a handle at either end (the one under the mouse is lit)
            const auto r = noteRect (hoverNote).toFloat().reduced (1);
            g.setColour (juce::Colours::white.withAlpha (hoverEdge == 0 ? .2f : .1f));
            g.fillRoundedRectangle (r, 4);
            for (const int edge : { -1, 1 })
            {
                const bool lit = hoverEdge == edge;
                if (! lit && r.getWidth() < 16)
                    continue;
                const float w = lit ? 4.0f : 2.0f, x = edge < 0 ? r.getX() + (lit ? 0 : 3) : r.getRight() - w - (lit ? 0 : 3);
                const auto bar = juce::Rectangle<float> (x, r.getY(), w, r.getHeight()).reduced (0, lit ? 0 : r.getHeight() * .25f);
                g.setColour (juce::Colours::white.withAlpha (lit ? 1.0f : .6f));
                g.fillRoundedRectangle (bar, w / 2);
            }
        }
        if (notes().size() == 0 && ! boxSelecting)
            drawEmptyHint (g, area, "Click to add a note, drag to move it or its ends to stretch it, right-click to delete");
    }
    else
    {
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 14));
        g.drawText ("Pick a channel in the channel rack", area, juce::Justification::centred, false);
    }
    if (boxSelecting)
    {
        const auto r = juce::Rectangle<int> (boxStart, boxEnd).toFloat();
        g.setColour (juce::Colour (0x335fd6bd));
        g.fillRect (r);
        g.setColour (juce::Colour (0xaa5fd6bd));
        g.drawRect (r, 1);
    }
    g.restoreState();

    // velocity lane
    const auto va = velArea();
    g.setColour (colours::bg1);
    g.fillRect (getLocalBounds().removeFromBottom (VH));
    drawCard (g, va.withTrimmedTop (4).reduced (4, 0).withTrimmedBottom (-6)); // the lane on a card, as in Settings (its foot below the view)
    g.setColour (colours::line.withAlpha (.5f)); // a guide at half velocity
    g.drawHorizontalLine (va.getBottom() - static_cast<int> (.5 * (VH - 12)) - 2, static_cast<float> (va.getX() + 8), static_cast<float> (va.getRight() - 8));
    g.setColour (colours::dim);
    g.setFont (font (Face::interSemiBold, 11));
    g.drawText ("VELOCITY", getLocalBounds().removeFromBottom (VH).withWidth (KW).reduced (8, 10), juce::Justification::topLeft, false);
    if (js::truthy (ch))
        if (auto* ns = notes().getArray())
        {
            g.saveState();
            g.reduceClipRegion (va);
            const auto c = hex (js::get (ch, "color").toString());
            for (auto& n : *ns)
            {
                const double v = js::isNullish (js::get (n, "v")) ? .8 : js::toNumber (n, "v");
                const float x = static_cast<float> (KW + js::toNumber (n, "s") * SW - scrollX);
                const float h = static_cast<float> (v * (VH - 12));
                const float base = static_cast<float> (va.getBottom()) - 2; // (where the velocity drag measures from)
                g.setColour (c.withAlpha (.8f));
                g.fillRoundedRectangle (x + 1, base - h, 3.0f, h, 1.5f);
                g.setColour (c);
                g.fillEllipse (x - 1.5f, base - h - 4, 8, 8);
                g.setColour (colours::bg0);
                g.drawEllipse (x - 1.5f, base - h - 4, 8, 8, 1.2f);
            }
            g.restoreState();
        }
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && onPlayhead (e.getPosition()))
    {
        phHeld = playPos;
        return;
    }
    if (e.mods.isMiddleButtonDown())
    {
        panFrom = e.position.toDouble();
        panScroll = { scrollX, scrollY };
        glide.stop();
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }
    const auto pos = e.getPosition();
    const auto ch = channel();
    if (! js::truthy (ch))
        return;
    if (pos.x < KW && pos.y < gridArea().getBottom())
    {
        if (onAudition) // a key: hear the note
            onAudition (ch, pitchAt (pos.y));
        return;
    }
    if (velArea().contains (pos))
    {
        state.beginGesture();
        drag = {};
        drag.velocity = true;
        mouseDrag (e);
        return;
    }
    if (! gridArea().contains (pos))
        return;
    auto ns = notes();
    auto* arr = ns.getArray();
    const int hit = noteAt (pos);
    pruneSelection();
    if (e.mods.isCommandDown() && ! e.mods.isPopupMenu())
    {
        // Ctrl-click a note adds or removes it; Ctrl-drag draws a box (Ctrl+Shift adds to the selection)
        if (hit >= 0)
        {
            const auto n = arr->getReference (hit);
            if (isSelected (n))
                selection.removeFirstMatchingValue (n);
            else
                selection.add (n);
            repaint();
            return;
        }
        boxSelecting = true;
        boxAdd = e.mods.isShiftDown();
        boxStart = boxEnd = pos;
        return;
    }
    state.commit();
    if (e.mods.isPopupMenu())
    {
        if (hit >= 0)
            arr->remove (hit);
        drag = {};
        drag.erase = true;
        state.changed();
        repaint();
        return;
    }
    const double len = js::toNumber (model::curPat (state.project()), "len");
    drag = {};
    const auto grab = hitAt (pos);
    if (grab.index < 0)
    {
        // a new note: snapped to the step (Alt: 1/8 step), the last length used
        const double sn = e.mods.isAltDown() ? FREE : 1.0;
        const double s = q8 (std::floor (stepAt (pos.x) / sn) * sn);
        const int p = pitchAt (pos.y);
        if (s < 0 || s >= len || p < LO || p > HI)
            return;
        auto n = js::object();
        js::set (n, "p", static_cast<double> (p));
        js::set (n, "s", s);
        js::set (n, "l", std::min (lastLen, len - s));
        js::set (n, "v", .8);
        arr->add (n);
        drag.index = arr->size() - 1;
    }
    else
    {
        drag.index = grab.index;
        drag.edge = grab.edge;
    }
    const auto& n = arr->getReference (drag.index);
    // the note joins (or starts) the selection; the whole selection moves with it
    if (! isSelected (n))
    {
        selection.clear();
        selection.add (n);
    }
    group.clear();
    for (auto& x : selection)
        group.push_back ({ x, js::toNumber (x, "s"), js::toNumber (x, "l"), static_cast<int> (js::toNumber (x, "p")) });
    drag.s0 = js::toNumber (n, "s");
    drag.l0 = js::toNumber (n, "l");
    drag.p0 = static_cast<int> (js::toNumber (n, "p"));
    drag.step = stepAt (pos.x);
    drag.row = (pos.y + scrollY) / rowH;
    drag.from = pos;
    hoverNote = drag.index;
    hoverEdge = drag.edge;
    setMouseCursor (drag.edge != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    beginDragAutoRepeat (30); // (held past the edge, the view keeps moving)
    state.changed();
    repaint();
    if (onAudition)
        onAudition (ch, drag.p0);
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (phHeld >= 0)
    {
        const double len = js::toNumber (model::curPat (state.project()), "len");
        playPos = phHeld = juce::jlimit (0.0, std::max (0.0, len - .001), stepAt (e.x));
        repaint();
        return;
    }
    if (panFrom.x >= 0)
    {
        const auto d = e.position.toDouble() - panFrom;
        scrollX = std::max (0.0, panScroll.x - d.x);
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), panScroll.y - d.y);
        glide.track (e.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        repaint();
        return;
    }
    const auto pos = e.getPosition();
    if (boxSelecting)
    {
        boxEnd = pos;
        repaint();
        return;
    }
    auto ns = notes();
    auto* arr = ns.getArray();
    if (arr == nullptr)
        return;
    if (drag.velocity)
    {
        // set the velocity of the notes under the mouse (by their start)
        const double s = stepAt (pos.x);
        const double v = juce::jlimit (.05, 1.0, (velArea().getBottom() - 2 - pos.y) / static_cast<double> (VH - 12));
        for (auto& n : *arr)
            if (std::abs (js::toNumber (n, "s") - s) < .5)
                js::set (n, "v", std::round (v * 100) / 100);
        state.changed();
        repaint();
        return;
    }
    if (drag.erase)
    {
        if (const int hit = noteAt (pos); hit >= 0)
        {
            arr->remove (hit);
            state.changed();
            repaint();
        }
        return;
    }
    if (drag.index < 0 || drag.index >= arr->size())
        return;
    auto n = arr->getReference (drag.index);
    const double len = js::toNumber (model::curPat (state.project()), "len");
    const double sn = e.mods.isAltDown() ? FREE : 1.0;
    // a click that shakes a little changes nothing
    if (! drag.moved && pos.getDistanceFrom (drag.from) < 3)
        return;
    drag.moved = true;
    scrollTowards (pos);
    const double ds = stepAt (pos.x) - drag.step;
    if (drag.edge != 0)
    {
        // either end, snapped to the grid; every selected note changes by as much
        const double at = drag.edge > 0 ? drag.s0 + drag.l0 : drag.s0, by = q8 (std::round ((at + ds) / sn) * sn) - at;
        for (auto& x : group)
        {
            const double shortest = std::min (sn, x.l), end = x.s + x.l;
            if (drag.edge > 0)
                js::set (x.note, "l", juce::jlimit (shortest, std::max (shortest, len - x.s), x.l + by));
            else
            {
                const double start = juce::jlimit (0.0, std::max (0.0, end - shortest), x.s + by);
                js::set (x.note, "s", start);
                js::set (x.note, "l", end - start);
            }
        }
        lastLen = js::toNumber (n, "l");
    }
    else
    {
        // (up or down only: a note that is off the grid stays where it is in time)
        const bool sideways = std::abs (ds) * stepWidth() >= 3;
        const double s = sideways ? q8 (std::round ((drag.s0 + ds) / sn) * sn) : drag.s0;
        const int p = juce::jlimit (LO, HI, drag.p0 - static_cast<int> (std::round ((pos.y + scrollY) / rowH - drag.row)));
        if (p != static_cast<int> (js::toNumber (n, "p")) && onAudition)
            onAudition (channel(), p);
        // the whole selection by the same amount, as far as all of it fits in the pattern and on the keys
        double dS = s - drag.s0;
        int dP = p - drag.p0;
        double first = 1e9, room = 1e9;
        int low = HI, high = LO;
        for (auto& x : group)
        {
            first = std::min (first, x.s);
            room = std::min (room, len - x.s - x.l);
            low = std::min (low, x.p);
            high = std::max (high, x.p);
        }
        dS = juce::jlimit (std::min (0.0, -first), std::max (0.0, room), dS);
        dP = juce::jlimit (std::min (0, LO - low), std::max (0, HI - high), dP);
        for (auto& x : group)
        {
            js::set (x.note, "s", x.s + dS);
            js::set (x.note, "p", static_cast<double> (x.p + dP));
        }
    }
    state.changed();
    repaint();
}

void PianoRoll::mouseUp (const juce::MouseEvent& e)
{
    if (phHeld >= 0)
    {
        // where the pattern started in the song (the step heard minus where it was in the pattern), plus
        // the new place: Song mode stays in this clip, Pattern mode wraps anyway
        const double base = std::floor (songAtPlay) - std::floor (model::localPos (state.project(), songAtPlay));
        const double to = (model::localPos (state.project(), songAtPlay) >= 0 ? base : 0) + phHeld;
        phHeld = -1;
        if (onSeek)
            onSeek (to);
        juce::ignoreUnused (e);
        return;
    }
    if (panFrom.x >= 0)
    {
        panFrom = { -1, -1 };
        setMouseCursor (juce::MouseCursor::NormalCursor);
        glide.scrollBy = [this] (double dx, double dy)
        {
            scrollX = std::max (0.0, scrollX + dx);
            scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), scrollY + dy);
            repaint();
        };
        glide.release (juce::Time::getMillisecondCounterHiRes());
        return;
    }
    if (boxSelecting)
    {
        boxSelecting = false;
        if (! boxAdd)
            selection.clear();
        const auto r = juce::Rectangle<int> (boxStart, boxEnd);
        const double s0 = stepAt (r.getX()), s1 = stepAt (r.getRight());
        const int p0 = pitchAt (r.getBottom()), p1 = pitchAt (r.getY());
        if (auto* ns = notes().getArray())
            for (auto& n : *ns)
            {
                const double s = js::toNumber (n, "s"), l = js::toNumber (n, "l");
                const int p = static_cast<int> (js::toNumber (n, "p"));
                if (s < s1 && s + l > s0 && p >= p0 && p <= p1 && ! isSelected (n))
                    selection.add (n);
            }
        repaint();
        return;
    }
    if (drag.velocity)
        state.endGesture();
    drag = {};
    beginDragAutoRepeat (0);
    hover (e.getPosition());
}

PianoRoll::Hit PianoRoll::hitAt (juce::Point<int> p) const
{
    if (! gridArea().contains (p))
        return {};
    if (const int i = noteAt (p); i >= 0)
    {
        // on a note: its ends are up to 10 px of it, always leaving the middle to move it by
        const auto r = noteRect (i);
        const int w = r.getWidth();
        if (p.x >= r.getRight() - std::min (10, w / 3))
            return { i, 1 };
        return { i, p.x < r.getX() + std::min (10, w / 4) ? -1 : 0 };
    }
    // just outside a note is its end too
    Hit best;
    int near = std::min (5, static_cast<int> (stepWidth() / 4)) + 1;
    const int n = notes().size(), pitch = pitchAt (p.y);
    for (int i = 0; i < n; ++i)
        if (static_cast<int> (js::toNumber (notes()[i], "p")) == pitch)
        {
            const auto r = noteRect (i);
            if (const int d = std::abs (p.x - r.getRight()); d < near)
            {
                near = d;
                best = { i, 1 };
            }
            if (const int d = std::abs (r.getX() - p.x); d < near)
            {
                near = d;
                best = { i, -1 };
            }
        }
    return best;
}

bool PianoRoll::onPlayhead (juce::Point<int> p) const
{
    // (a note under it goes first: while the pattern plays the line keeps running over them)
    return playPos >= 0 && onSeek && gridArea().contains (p) && std::abs (p.x - (KW + playPos * stepWidth() - scrollX)) <= 5 && hitAt (p).index < 0;
}

void PianoRoll::scrollTowards (juce::Point<int> p)
{
    const auto g = gridArea();
    const double len = js::toNumber (model::curPat (state.project()), "len");
    const auto past = [] (int v, int lo, int hi) { return v < lo ? v - lo : v > hi ? v - hi : 0; };
    const double dx = juce::jlimit (-24, 24, past (p.x, g.getX(), g.getRight()) / 2), dy = juce::jlimit (-16, 16, past (p.y, g.getY(), g.getBottom()) / 2);
    if (dx < 0 || (dx > 0 && scrollX < len * stepWidth() - g.getWidth()))
        scrollX = juce::jlimit (0.0, std::max (scrollX, len * stepWidth() - g.getWidth()), scrollX + dx);
    if (dy != 0)
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (g.getHeight())), scrollY + dy);
}

juce::Rectangle<int> PianoRoll::noteRect (int i) const
{
    const auto n = notes()[i];
    const double x = KW + js::toNumber (n, "s") * stepWidth() - scrollX, y = (HI - js::toNumber (n, "p")) * rowH - scrollY;
    return juce::Rectangle<double> (x, y, std::max (3.0, js::toNumber (n, "l") * stepWidth()), rowH).toNearestInt();
}

void PianoRoll::mouseExit (const juce::MouseEvent&)
{
    if (hoverNote >= 0 && hoverNote < notes().size())
        repaint (noteRect (hoverNote).expanded (2));
    hoverNote = -1;
    hoverEdge = 0;
}

void PianoRoll::hover (juce::Point<int> p)
{
    const auto over = js::truthy (channel()) ? hitAt (p) : Hit {};
    const bool line = onPlayhead (p);
    if (over.index != hoverNote || over.edge != hoverEdge)
    {
        if (hoverNote >= 0 && hoverNote < notes().size())
            repaint (noteRect (hoverNote).expanded (2));
        hoverNote = over.index;
        hoverEdge = over.edge;
        if (hoverNote >= 0)
            repaint (noteRect (hoverNote).expanded (2));
    }
    // the cursor says what a drag will do: stretch at a note's ends, move on its body, draw elsewhere
    setMouseCursor (line || over.edge != 0     ? juce::MouseCursor::LeftRightResizeCursor
                    : over.index >= 0          ? juce::MouseCursor::DraggingHandCursor
                    : velArea().contains (p)   ? juce::MouseCursor::UpDownResizeCursor
                                               : juce::MouseCursor::NormalCursor);
    if (! onHint)
        return;
    if (line)
        onHint ("The playhead: drag it to play from somewhere else in this pattern");
    else if (over.edge != 0)
        onHint (juce::String (over.edge < 0 ? "The note's start" : "The note's end") + ": drag it left or right to change the length. Alt: off the grid.");
    else if (over.index >= 0)
        onHint ("Drag the note to move it, or one of its ends to change its length. Right-click deletes it. Alt: off the grid.");
    else if (gridArea().contains (p))
        onHint ("Click to add a note. Ctrl-drag picks several. Alt places it off the grid.");
    else
        onHint ({});
}

void PianoRoll::mouseMove (const juce::MouseEvent& e) { hover (e.getPosition()); }

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double d = w.deltaY * 120;
    if (e.mods.isCtrlDown())
    {
        // zoom at the mouse
        const double s = stepAt (e.x);
        zoom = juce::jlimit (.35, 16.0, zoom * (d > 0 ? 1.15 : 1 / 1.15));
        scrollX = std::max (0.0, s * stepWidth() - (e.x - KW));
    }
    else if (e.mods.isAltDown())
        rowH = juce::jlimit (8, 40, rowH + (d > 0 ? 2 : -2));
    else if (e.mods.isShiftDown())
        scrollX = std::max (0.0, scrollX - d);
    else
        scrollY = juce::jlimit (0.0, std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight())), scrollY - d);
    repaint();
}
bool PianoRoll::isSelected (const juce::var& n) const
{
    for (auto& x : selection)
        if (x.getDynamicObject() == n.getDynamicObject())
            return true;
    return false;
}

void PianoRoll::pruneSelection()
{
    // notes that are no longer in the pattern (after an undo, another channel) leave the selection
    const auto* ns = notes().getArray();
    for (int i = selection.size(); --i >= 0;)
    {
        bool found = false;
        if (ns != nullptr)
            for (auto& n : *ns)
                found = found || n.getDynamicObject() == selection.getReference (i).getDynamicObject();
        if (! found)
            selection.remove (i);
    }
}

bool PianoRoll::handleKey (const juce::KeyPress& key, juce::juce_wchar letter)
{
    auto* ns = notes().getArray();
    if (ns == nullptr)
        return false;
    pruneSelection();
    const auto mods = key.getModifiers();
    const bool ctrl = mods.isCommandDown();
    const double len = js::toNumber (model::curPat (state.project()), "len");
    {
        // Home / End: to the start or the end; Page Up / Down: a screen up or down (roll.js keys)
        const double maxY = std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight()));
        const double page = gridArea().getHeight() * .9;
        if (key.isKeyCode (juce::KeyPress::homeKey)) { scrollX = 0; repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::endKey)) { scrollX = std::max (0.0, len * stepWidth() - gridArea().getWidth() * .8); repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::pageUpKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY - page); repaint(); return true; }
        if (key.isKeyCode (juce::KeyPress::pageDownKey)) { scrollY = juce::jlimit (0.0, maxY, scrollY + page); repaint(); return true; }
    }
    const auto changed = [this] { state.changed(); repaint(); };
    if (ctrl && letter == 'a')
    {
        selection.clear();
        for (auto& n : *ns)
            selection.add (n);
        repaint();
        return true;
    }
    if (ctrl && letter == 'q')
    {
        const auto done = "Quantized " + (selection.isEmpty() ? juce::String ("all notes") : juce::String (selection.size()) + " selected note" + (selection.size() == 1 ? "" : "s")) + " to the grid";
        applyTool ([] (auto& t, double len) {
            for (auto& n : t) js::set (n, "s", q8 (juce::jlimit (0.0, len - std::min (js::toNumber (n, "l"), len), std::round (js::toNumber (n, "s"))))); }, done);
        return true;
    }
    if (ctrl && letter == 'd')
    {
        selection.clear();
        repaint();
        return true;
    }
    const auto plural = [] (int n, const char* w) { return juce::String (n) + " " + w + (n == 1 ? "" : "s"); };
    const auto toast = [this] (const juce::String& t) { if (onToast) onToast (t); };
    const auto dot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
    if (key == juce::KeyPress::escapeKey && ! selection.isEmpty())
    {
        selection.clear();
        repaint();
        return true;
    }
    if (ctrl && (letter == 'c' || letter == 'x'))
    {
        // roll.js copyNotes: the selection, or (copying) all of them; cutting needs a selection
        const juce::Array<juce::var> a = ! selection.isEmpty() ? selection : letter == 'x' ? juce::Array<juce::var>() : *ns;
        if (a.isEmpty())
        {
            toast (letter == 'x' ? "Select notes to cut first (Ctrl-drag around them)" : "No notes to copy");
            return true;
        }
        double s0 = 1e9, e0 = 0;
        for (auto& n : a)
        {
            s0 = std::min (s0, js::toNumber (n, "s"));
            e0 = std::max (e0, js::toNumber (n, "s") + js::toNumber (n, "l"));
        }
        clipboard = {};
        for (auto& n : a)
            clipboard.notes.add (js::deepCopy (n));
        clipboard.ch = js::get (channel(), "id").toString();
        clipboard.pat = js::get (model::curPat (state.project()), "id").toString();
        clipboard.span = musSpan (e0 - s0);
        if (letter == 'x')
        {
            state.commit();
            for (auto& n : a)
                ns->removeFirstMatchingValue (n);
            selection.clear();
            changed();
        }
        toast ((letter == 'x' ? "Cut " : "Copied ") + plural (a.size(), "note") + dot + "Ctrl+V pastes");
        return true;
    }
    if (ctrl && letter == 'v')
    {
        // roll.js pasteNotes: where they came from; pasted again over the originals, they tile forward
        if (clipboard.notes.isEmpty())
        {
            toast ("Nothing to paste" + dot + "copy notes with Ctrl+C first");
            return true;
        }
        const auto& cb = clipboard;
        const bool same = cb.ch == js::get (channel(), "id").toString() && cb.pat == js::get (model::curPat (state.project()), "id").toString()
                          && std::all_of (cb.notes.begin(), cb.notes.end(), [ns] (const juce::var& c)
                                          { return std::any_of (ns->begin(), ns->end(), [&c] (const juce::var& n) {
                                                return js::toNumber (n, "p") == js::toNumber (c, "p") && std::abs (js::toNumber (n, "s") - js::toNumber (c, "s")) < 1e-6
                                                       && std::abs (js::toNumber (n, "l") - js::toNumber (c, "l")) < 1e-6; }); });
        const double off = same ? cb.span * (cb.n + 1) : 0;
        juce::Array<juce::var> fit;
        for (auto& c : cb.notes)
            if (js::toNumber (c, "s") + off < len - FREE / 2)
                fit.add (c);
        if (fit.isEmpty())
        {
            toast ("No room left in this pattern" + dot + "make it longer, or paste into another pattern or channel");
            return true;
        }
        if (same)
            ++clipboard.n;
        state.commit();
        selection.clear();
        for (auto& c : fit)
        {
            auto n = js::deepCopy (c);
            const double s = q8 (js::toNumber (c, "s") + off);
            js::set (n, "s", s);
            js::set (n, "l", q8 (std::min (js::toNumber (c, "l"), len - s)));
            ns->add (n);
            selection.add (n);
        }
        changed();
        toast ("Pasted " + plural (fit.size(), "note") + (fit.size() < cb.notes.size() ? dot + juce::String (cb.notes.size() - fit.size()) + " didn't fit" : juce::String()));
        return true;
    }
    if (ctrl && letter == 'b')
    {
        // roll.js dupNotes: right after the selection, the span rounded to a musical length
        if (selection.isEmpty())
        {
            toast ("Select notes to duplicate first");
            return true;
        }
        double s0 = 1e9, e0 = 0;
        for (auto& n : selection)
        {
            s0 = std::min (s0, js::toNumber (n, "s"));
            e0 = std::max (e0, js::toNumber (n, "s") + js::toNumber (n, "l"));
        }
        const double off = musSpan (e0 - s0);
        juce::Array<juce::var> fit;
        for (auto& n : selection)
            if (js::toNumber (n, "s") + off + js::toNumber (n, "l") <= len + 1e-6)
                fit.add (n);
        if (fit.isEmpty())
        {
            toast ("No room after the selection" + dot + "make the pattern longer");
            return true;
        }
        state.commit();
        selection.clear();
        for (auto& n : fit)
        {
            auto c = js::deepCopy (n);
            js::set (c, "s", q8 (js::toNumber (n, "s") + off));
            ns->add (c);
            selection.add (c);
        }
        changed();
        return true;
    }
    if (selection.isEmpty())
    {
        // roll.js: with nothing selected the arrows move the view (4 steps or 3 rows; Shift four times as far)
        const int code = key.getKeyCode();
        const double m = mods.isShiftDown() ? 4 : 1;
        const double maxY = std::max (0.0, (HI - LO + 1) * rowH - static_cast<double> (gridArea().getHeight()));
        if (ctrl || mods.isAltDown())
            return false;
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
            scrollX = std::max (0.0, scrollX + (code == juce::KeyPress::rightKey ? 1 : -1) * 4 * stepWidth() * m);
        else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
            scrollY = juce::jlimit (0.0, maxY, scrollY + (code == juce::KeyPress::downKey ? 1 : -1) * 3 * rowH * m);
        else
            return false;
        repaint();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        state.commit();
        for (auto& n : selection)
            ns->removeFirstMatchingValue (n);
        const int k = selection.size();
        selection.clear();
        changed();
        toast ("Deleted " + plural (k, "note") + dot + "Ctrl+Z brings them back");
        return true;
    }
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        // roll.js: arrows nudge the selection, a semitone or a step (Shift or Ctrl: an octave or a beat; Alt:
        // an eighth of a step); at an edge nothing moves and a toast says why
        const bool vertical = code == juce::KeyPress::upKey || code == juce::KeyPress::downKey;
        const bool big = mods.isShiftDown() || ctrl;
        const double dp = vertical ? (code == juce::KeyPress::upKey ? 1 : -1) * (big ? 12 : 1) : 0;
        const double ds = vertical ? 0 : (code == juce::KeyPress::rightKey ? 1 : -1) * (big ? 4 : mods.isAltDown() ? FREE : 1);
        for (auto& n : selection)
            if (! (js::toNumber (n, "p") + dp >= LO && js::toNumber (n, "p") + dp <= HI && js::toNumber (n, "s") + ds >= -1e-6
                   && js::toNumber (n, "s") + ds + js::toNumber (n, "l") <= len + 1e-6))
            {
                toast ("The selection is already at the edge");
                return true;
            }
        state.beginGesture();
        for (auto& n : selection)
        {
            js::set (n, "p", js::toNumber (n, "p") + dp);
            js::set (n, "s", q8 (js::toNumber (n, "s") + ds));
        }
        state.endGesture();
        changed();
        if (vertical && onAudition)
            onAudition (channel(), static_cast<int> (js::toNumber (selection.getFirst(), "p")));
        return true;
    }
    return false;
}
} // namespace bb::ui
