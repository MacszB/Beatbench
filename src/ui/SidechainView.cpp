#include "ui/SidechainView.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/Sidechain.h"

#include <cmath>

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
const juce::Colour mint (0xff5fd6bd);
const std::vector<std::pair<double, const char*>> lens { { 1, "1/16" }, { 2, "1/8" }, { 3, "1/8 dotted" }, { 4, "1/4 (a beat)" }, { 6, "1/4 dotted" }, { 8, "1/2" }, { 16, "1 bar" } };
const std::vector<std::pair<const char*, const char*>> shapes { { "pump", "Pump" }, { "smooth", "Smooth" }, { "hard", "Hard" }, { "gentle", "Gentle" },
                                                                { "bounce", "Bounce" }, { "swell", "Swell" }, { "gate", "Gate" }, { "ramp", "Ramp" } };
// sidechain.js PRESETS (rhythm: x a dip, o a soft one)
struct Preset { const char* name; const char* shape; double len, amt; const char* band; double xover; const char* rhythm; };
const std::vector<Preset> presets {
    { "Classic duck", "pump", 2, .6, "full", 0, "" }, { "Big pump", "pump", 4, .85, "full", 0, "" }, { "Subtle glue", "smooth", 2, .3, "full", 0, "" },
    { "Gentle wave", "gentle", 4, .6, "full", 0, "" }, { "Hard chop", "hard", 2, 1, "full", 0, "" }, { "Clean low end", "pump", 2, 1, "low", 160, "" },
    { "808 room", "gentle", 1, .85, "low", 120, "" }, { "Bouncy", "bounce", 4, .75, "full", 0, "" }, { "Breathing", "swell", 4, .7, "full", 0, "" },
    { "Airy pulse", "pump", 2, .8, "high", 1800, "" }, { "Offbeat pump", "pump", 4, .85, "full", 0, "--x---x---x---x-" },
    { "Half-time", "pump", 8, .8, "full", 0, "x-------x-------" }, { "Trance gate", "gate", 1, 1, "full", 0, "xxxxxxxxxxxxxxxx" },
    { "Trance gate (accents)", "gate", 1, 1, "full", 0, "xoxoxoxoxoxoxoxo" }, { "Stutter", "ramp", 1, .9, "full", 0, "xx-xx-x-xx-xx-x-" } };
juce::var rhythmOf (const juce::String& r)
{
    juce::Array<juce::var> a;
    for (auto c : r)
        a.add (c == 'x' || c == 'X' ? 1.0 : c == 'o' || c == 'O' ? .5 : 0.0);
    return a;
}
juce::var shapeVar (const juce::String& name)
{
    const auto& m = model::ascShapes();
    const auto& p = m.count (name) != 0 ? m.at (name) : m.at ("pump");
    juce::Array<juce::var> a;
    for (auto& [x, y, t] : p)
        a.add (juce::Array<juce::var> { x, y, t });
    return a;
}
juce::String dB (double v)
{
    if (v >= .999)
        return "silent";
    if (v <= .001)
        return "0 dB";
    return juce::String (20 * std::log10 (1 - v), 1) + " dB";
}
// a small row component for the side panel
class Row final : public juce::Component
{
public:
    explicit Row (int h) { setSize (100, h); }
};
} // namespace

// ---------------------------------------------------------------------------
// The curve: volume (up) over the dip's length (across).
class SidechainView::Curve final : public juce::Component
{
public:
    explicit Curve (SidechainView& o) : owner (o) {}
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (14, 12); }
    juce::Point<float> toXY (double x, double y) const
    {
        const auto r = area();
        return { r.getX() + static_cast<float> (x) * r.getWidth(), r.getBottom() - static_cast<float> (y) * r.getHeight() };
    }
    std::pair<double, double> fromXY (juce::Point<float> p) const
    {
        const auto r = area();
        return { std::clamp ((p.x - r.getX()) / r.getWidth(), 0.0f, 1.0f), std::clamp ((r.getBottom() - p.y) / r.getHeight(), 0.0f, 1.0f) };
    }
    model::CurvePoints pts() const { return model::curvePoints (js::get (owner.asc(), "curve")); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff14171c));
        const auto r = area();
        const auto a = owner.asc();
        // the grid: 16ths across the length, quarters of volume up
        const double len = js::toNumber (a, "len");
        g.setColour (juce::Colour (0xff232832));
        for (int i = 1; i < static_cast<int> (len); ++i)
            g.drawVerticalLine (static_cast<int> (r.getX() + r.getWidth() * i / len), r.getY(), r.getBottom());
        for (int i = 1; i < 4; ++i)
            g.drawHorizontalLine (static_cast<int> (r.getBottom() - r.getHeight() * i / 4), r.getX(), r.getRight());
        g.setColour (juce::Colour (0xff2c323c));
        g.drawRect (r, 1.0f);
        // the curve, and below it what the depth makes of it
        const auto p = pts();
        juce::Path path, fill;
        const double amt = js::toNumber (a, "amt");
        for (int i = 0; i <= 400; ++i)
        {
            const double x = i / 400.0, y = model::ascCurve (p, x);
            const auto pt = toXY (x, y);
            const auto real = toXY (x, 1 - amt * (1 - y));
            if (i == 0)
            {
                path.startNewSubPath (pt);
                fill.startNewSubPath (r.getX(), r.getY());
                fill.lineTo (real);
            }
            else
            {
                path.lineTo (pt);
                fill.lineTo (real);
            }
        }
        fill.lineTo (r.getRight(), r.getY());
        fill.closeSubPath();
        const bool on = js::truthy (js::get (a, "on"));
        g.setColour (mint.withAlpha (on ? .16f : .07f));
        g.fillPath (fill);
        g.setColour (on ? mint : colours::dim);
        g.strokePath (path, juce::PathStrokeType (2.0f));
        for (size_t i = 0; i < p.size(); ++i)
        {
            const auto pt = toXY (p[i][0], p[i][1]);
            g.setColour (static_cast<int> (i) == drag ? juce::Colours::white : juce::Colour (0xffdfe3ea));
            g.fillEllipse (pt.x - 5, pt.y - 5, 10, 10);
            g.setColour (juce::Colour (0xff14171c));
            g.drawEllipse (pt.x - 5, pt.y - 5, 10, 10, 2);
        }
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 11));
        g.drawText ("Drag the points; double-click adds one, right-click removes it, Shift-drag a segment bends it", r.reduced (6, 4), juce::Justification::topRight, true);
    }

    int pointAt (juce::Point<float> m) const
    {
        const auto p = pts();
        for (size_t i = 0; i < p.size(); ++i)
            if (toXY (p[i][0], p[i][1]).getDistanceFrom (m) < 9)
                return static_cast<int> (i);
        return -1;
    }
    double snapped (double v, double step) const { return owner.snap ? std::round (v / step) * step : v; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drag = pointAt (e.position);
        bending = -1;
        if (e.mods.isPopupMenu())
        {
            if (drag > 0 && drag < static_cast<int> (pts().size()) - 1)
            {
                const int i = drag;
                owner.change ([i] (juce::var& a) { js::get (a, "curve").getArray()->remove (i); }, false, true);
            }
            drag = -1;
            return;
        }
        if (drag < 0 && e.mods.isShiftDown())
        {
            // the segment under the pointer: its tension
            const auto [x, y] = fromXY (e.position);
            juce::ignoreUnused (y);
            const auto p = pts();
            for (size_t i = 0; i + 1 < p.size(); ++i)
                if (x >= p[i][0] && x <= p[i + 1][0])
                    bending = static_cast<int> (i);
            startT = bending >= 0 ? p[static_cast<size_t> (bending)][2] : 0;
            startY = e.position.y;
        }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (bending >= 0)
        {
            const int i = bending;
            const double t = std::clamp (startT + (e.position.y - startY) / 120.0, -.95, .95);
            owner.change ([i, t] (juce::var& a) { js::get (a, "curve")[i].getArray()->set (2, t); }, true, true);
            return;
        }
        if (drag < 0)
            return;
        auto [x, y] = fromXY (e.position);
        const auto p = pts();
        const int i = drag, n = static_cast<int> (p.size());
        // the ends stay at the ends; the others between their neighbours
        if (i == 0)
            x = 0;
        else if (i == n - 1)
            x = 1;
        else
            x = std::clamp (snapped (x, 1.0 / (16 * js::toNumber (owner.asc(), "len"))), p[static_cast<size_t> (i - 1)][0] + .001, p[static_cast<size_t> (i + 1)][0] - .001);
        y = snapped (y, .05);
        owner.change ([i, x, y] (juce::var& a)
        {
            auto* pt = js::get (a, "curve")[i].getArray();
            pt->set (0, x);
            pt->set (1, y);
        }, true, true);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        drag = bending = -1;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const auto [x, y] = fromXY (e.position);
        if (pointAt (e.position) >= 0 || x <= 0 || x >= 1)
            return;
        owner.change ([x, y] (juce::var& a)
        {
            auto* c = js::get (a, "curve").getArray();
            int at = c->size() - 1;
            for (int i = 0; i < c->size(); ++i)
                if (js::toNumber (c->getReference (i)[0]) > x)
                {
                    at = i;
                    break;
                }
            c->insert (at, juce::Array<juce::var> { x, y, 0.0 });
        }, false, true);
    }
    SidechainView& owner;
    int drag = -1, bending = -1;
    double startT = 0;
    float startY = 0;
};

// ---------------------------------------------------------------------------
SidechainView::SidechainView (model::ProjectState& st, model::Settings& s) : state (st), settings (s)
{
    curve = std::make_unique<Curve> (*this);
    addAndMakeVisible (*curve);
    onBtn.onClick = [this] { change ([] (juce::var& a) { js::set (a, "on", true); }); };
    offBtn.onClick = [this] { change ([] (juce::var& a) { js::set (a, "on", false); }); };
    onBtn.setTooltip ("Switch the automatic sidechain on: everything melodic ducks under the kick");
    preset.setTooltip ("Presets set the shape, length, depth and band; a rhythm preset brings its own trigger rhythm");
    preset.onChange = [this]
    {
        const auto name = preset.getText();
        for (auto& p : allPresets())
            if (js::get (p, "name").toString() == name)
            {
                applyPreset (p);
                return;
            }
    };
    savePreset.setTooltip ("Keep these settings as a preset of your own");
    savePreset.onClick = [this]
    {
        auto* w = new juce::AlertWindow ("Save the sidechain as a preset", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", "My sidechain");
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim().substring (0, 40);
            if (r != 1 || name.isEmpty())
                return;
            const auto a = asc();
            auto p = js::object();
            js::set (p, "name", name);
            for (auto k : { "curve", "len", "amt", "band", "xover", "vel", "off" })
                js::set (p, k, js::deepCopy (js::get (a, k)));
            if (js::get (a, "src").toString() == "rhythm")
                js::set (p, "rhythm", js::deepCopy (js::get (a, "steps")));
            juce::Array<juce::var> mine;
            if (auto* m = settings.get ("ascPresets").getArray())
                for (auto& x : *m)
                    if (js::get (x, "name").toString() != name)
                        mine.add (x);
            mine.add (p);
            settings.set ("ascPresets", mine);
            change ([name] (juce::var& x) { js::set (x, "preset", name); js::set (x, "base", name); });
        }), true);
    };
    delPreset.onClick = [this]
    {
        const auto name = js::get (asc(), "preset").toString();
        juce::Array<juce::var> mine;
        if (auto* m = settings.get ("ascPresets").getArray())
            for (auto& x : *m)
                if (js::get (x, "name").toString() != name)
                    mine.add (x);
        settings.set ("ascPresets", mine);
        refresh();
    };
    bypass.setTooltip ("Hold to hear the mix without the sidechain");
    bypass.onStateChange = [this]
    {
        static bool was = false;
        const bool down = bypass.isDown();
        if (down != was && onBypass)
            onBypass (down);
        was = down;
    };
    for (auto& [k, n] : shapes)
    {
        auto* b = shapeBtns.add (new juce::TextButton (n));
        b->setClickingTogglesState (false);
        b->onClick = [this, key = juce::String (k)]
        {
            change ([key] (juce::var& a)
            {
                js::set (a, "curve", shapeVar (key));
                js::set (a, "shape", key);
            }, false, true);
        };
        addAndMakeVisible (b);
    }
    flip.setTooltip ("Mirror the curve in time");
    flip.onClick = [this]
    {
        change ([] (juce::var& a)
        {
            auto p = model::curvePoints (js::get (a, "curve"));
            juce::Array<juce::var> out;
            for (size_t i = p.size(); i-- > 0;)
            {
                // the tension of a segment moves to its mirror, bent the other way
                const double t = i > 0 ? -p[i - 1][2] : 0;
                out.add (juce::Array<juce::var> { 1 - p[i][0], p[i][1], t });
            }
            js::set (a, "curve", out);
            js::set (a, "shape", "custom");
        }, false, true);
    };
    snapBtn.setTooltip ("Snap points to the grid and to 5% steps");
    snapBtn.onClick = [this] { snap = ! snap; refresh(); };
    for (auto& [v, n] : lens)
        lenBox.addItem (n, static_cast<int> (v));
    lenBox.setTooltip ("How long one dip lasts, in time with the song");
    lenBox.onChange = [this] { const double v = lenBox.getSelectedId(); change ([v] (juce::var& a) { js::set (a, "len", v); }, false, true); };
    fit.setTooltip ("Set the length to the usual gap between hits, so each dip recovers right before the next one");
    fit.onClick = [this]
    {
        // sidechain.js gaps / ascFit
        const auto& S = state.project();
        const auto a = asc();
        std::vector<int> hits;
        int len = 16;
        if (const auto r = model::ascRhythm (S, a))
        {
            for (int i = 0; i < 16; ++i)
                if ((*r)[static_cast<size_t> (i)] != 0)
                    hits.push_back (i);
        }
        else
        {
            const auto p = model::curPat (S);
            len = static_cast<int> (js::toNumber (p, "len"));
            std::set<int> set;
            for (auto& c : model::ascSources (S, a))
            {
                const auto d = js::get (js::get (p, "data"), js::get (c, "id").toString());
                if (auto* st = js::get (d, "steps").getArray())
                    for (int i = 0; i < st->size() && i < len; ++i)
                        if (js::toNumber (st->getReference (i)) != 0)
                            set.insert (i);
                if (auto* ns = js::get (d, "notes").getArray())
                    for (auto& n : *ns)
                        if (const int i = static_cast<int> (std::floor (js::toNumber (n, "s"))); i >= 0 && i < len)
                            set.insert (i);
            }
            hits.assign (set.begin(), set.end());
        }
        if (hits.empty())
        {
            if (onToast)
                onToast ("No hits to fit to");
            return;
        }
        std::map<int, int> n;
        if (hits.size() == 1)
            n[len] = 1;
        else
            for (size_t i = 0; i < hits.size(); ++i)
                ++n[(i + 1 < hits.size() ? hits[i + 1] : hits[0] + len) - hits[i]];
        int gap = 0, best = -1;
        for (auto& [g, c] : n)
            if (c > best)
            {
                best = c;
                gap = g;
            }
        int L = 1;
        for (int v : { 16, 8, 6, 4, 3, 2, 1 })
            if (v <= gap)
            {
                L = v;
                break;
            }
        change ([L] (juce::var& x) { js::set (x, "len", L); }, false, true);
    };
    velBtn.setTooltip ("Softer hits duck less, harder hits more");
    velBtn.onClick = [this] { change ([] (juce::var& a) { js::set (a, "vel", ! js::truthy (js::get (a, "vel"))); }); };
    depth = std::make_unique<Knob> (0.0, 1.0, .6, "Sidechain depth");
    depth->onValueChange = [this] { const double v = depth->getValue(); change ([v] (juce::var& a) { js::set (a, "amt", v); }, true); };
    timing = std::make_unique<Knob> (-.04, .04, 0.0, "Sidechain timing: early ducks before the hit, late after it");
    timing->onValueChange = [this] { const double v = timing->getValue(); change ([v] (juce::var& a) { js::set (a, "off", v); }, true); };
    for (auto* b : { &onBtn, &offBtn, &snapBtn, &velBtn })
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    for (auto* b : shapeBtns)
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    for (auto* c : std::initializer_list<juce::Component*> { &onBtn, &offBtn, &preset, &savePreset, &delPreset, &bypass, &flip, &snapBtn, &lenBox, &fit, &velBtn, depth.get(), timing.get() })
        addAndMakeVisible (c);
    sideView.setViewedComponent (&side, false);
    sideView.setScrollBarsShown (true, false);
    addAndMakeVisible (sideView);
    refresh();
}

SidechainView::~SidechainView() = default;

juce::var SidechainView::asc() const { return model::ascOf (state.project()); }

void SidechainView::change (const std::function<void (juce::var&)>& f, bool gesture, bool custom)
{
    if (gesture)
        state.beginGesture();
    else
        state.commit();
    auto& S = state.project();
    model::ascEnsure (S);
    auto a = js::get (S, "asc");
    f (a);
    if (custom)
    {
        js::set (a, "preset", "Custom");
        own (a, "shape");
    }
    state.changed();
}

void SidechainView::own (juce::var& a, const juce::String& kind, const juce::String& id)
{
    auto ap = js::get (a, "ap");
    if (! js::truthy (js::get (ap, "on")))
        return;
    auto locks = js::get (ap, "locks");
    if (! locks.isObject())
    {
        locks = js::object();
        js::set (ap, "locks", locks);
    }
    if (kind == "chan")
    {
        if (! js::get (locks, "chans").isObject())
            js::set (locks, "chans", js::object());
        js::set (js::get (locks, "chans"), id, true);
        js::remove (js::get (js::get (a, "chans"), id), "ap");
    }
    else
        js::set (locks, kind, true);
}

juce::Array<juce::var> SidechainView::allPresets() const
{
    juce::Array<juce::var> out;
    for (auto& p : presets)
    {
        auto o = js::object();
        js::set (o, "name", p.name);
        js::set (o, "curve", shapeVar (p.shape));
        js::set (o, "shape", p.shape);
        js::set (o, "len", p.len);
        js::set (o, "amt", p.amt);
        js::set (o, "band", p.band);
        if (p.xover > 0)
            js::set (o, "xover", p.xover);
        if (juce::String (p.rhythm).isNotEmpty())
            js::set (o, "rhythm", rhythmOf (p.rhythm));
        out.add (o);
    }
    if (auto* m = settings.get ("ascPresets").getArray())
        for (auto& x : *m)
            out.add (x);
    return out;
}

void SidechainView::applyPreset (const juce::var& p)
{
    // B.ascApply, then on
    change ([p] (juce::var& a)
    {
        js::set (a, "curve", js::deepCopy (js::get (p, "curve")));
        js::set (a, "shape", js::isNullish (js::get (p, "shape")) ? juce::var ("custom") : js::get (p, "shape"));
        js::set (a, "len", js::isNullish (js::get (p, "len")) ? juce::var (2) : js::get (p, "len"));
        js::set (a, "amt", js::isNullish (js::get (p, "amt")) ? juce::var (.6) : js::get (p, "amt"));
        js::set (a, "band", js::isNullish (js::get (p, "band")) ? juce::var ("full") : js::get (p, "band"));
        if (! js::isNullish (js::get (p, "xover")))
            js::set (a, "xover", js::get (p, "xover"));
        js::set (a, "vel", js::truthy (js::get (p, "vel")));
        js::set (a, "off", js::isNullish (js::get (p, "off")) ? juce::var (0) : js::get (p, "off"));
        if (js::get (p, "rhythm").isArray())
        {
            js::set (a, "src", "rhythm");
            js::set (a, "steps", js::deepCopy (js::get (p, "rhythm")));
        }
        else if (js::get (a, "src").toString() == "rhythm")
            js::set (a, "src", "auto");
        js::set (a, "preset", js::get (p, "name"));
        js::set (a, "base", js::get (p, "name"));
        js::set (a, "on", true);
    });
}

juce::String SidechainView::summary() const
{
    // B.ascSummary
    const auto& S = state.project();
    const auto a = asc();
    const auto tg = model::ascTargets (S, a);
    const auto src = model::ascSources (S, a);
    const auto r = model::ascRhythm (S, a);
    const juce::String s = tg.size() == 1 ? "s" : "";
    juce::StringArray names;
    for (auto& c : tg)
        names.add (js::get (c, "name").toString());
    const auto who = tg.isEmpty() ? juce::String ("nothing yet") : tg.size() <= 4 ? names.joinIntoString (", ") : juce::String (tg.size()) + " channels";
    juce::StringArray srcNames;
    for (auto& c : src)
        srcNames.add (js::get (c, "name").toString());
    const auto how = r ? (js::get (a, "src").toString() == "rhythm" ? "pump" + s + " to the sidechain's own rhythm" : "pump" + s + " on every beat (no kick found)")
                       : ! src.isEmpty() ? "duck" + s + " under " + srcNames.joinIntoString (" and ") : "wait" + s + " for a trigger channel";
    const auto band = js::get (a, "band").toString();
    const auto x = juce::String (juce::roundToInt (js::toNumber (a, "xover")));
    return who + " " + how + (band == "low" ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "lows only, under " + x + " Hz"
                                            : band == "high" ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "highs only, above " + x + " Hz" : juce::String());
}

void SidechainView::refresh()
{
    const auto a = asc();
    const bool on = js::truthy (js::get (a, "on"));
    onBtn.setToggleState (on, juce::dontSendNotification);
    offBtn.setToggleState (! on, juce::dontSendNotification);

    preset.clear (juce::dontSendNotification);
    int id = 1;
    const auto cur = js::get (a, "preset").toString();
    bool found = false, mine = false;
    for (auto& p : allPresets())
    {
        const auto n = js::get (p, "name").toString();
        preset.addItem (n, id);
        if (n == cur)
        {
            preset.setSelectedId (id, juce::dontSendNotification);
            found = true;
            mine = id > static_cast<int> (presets.size());
        }
        ++id;
    }
    if (! found)
    {
        const auto base = js::get (a, "base").toString();
        preset.addItem (cur == "Autopilot" ? juce::String ("Autopilot") : base.isNotEmpty() ? base + " (edited)" : juce::String ("Custom"), id);
        preset.setSelectedId (id, juce::dontSendNotification);
    }
    delPreset.setVisible (mine);
    const auto shape = js::get (a, "shape").toString();
    for (size_t i = 0; i < shapes.size(); ++i)
        shapeBtns[static_cast<int> (i)]->setToggleState (shape == shapes[i].first, juce::dontSendNotification);
    snapBtn.setToggleState (snap, juce::dontSendNotification);
    lenBox.setSelectedId (static_cast<int> (js::toNumber (a, "len")), juce::dontSendNotification);
    velBtn.setToggleState (js::truthy (js::get (a, "vel")), juce::dontSendNotification);
    velBtn.setEnabled (js::get (a, "src").toString() != "rhythm");
    if (! depth->isMouseButtonDown())
        depth->setValue (js::toNumber (a, "amt"), juce::dontSendNotification);
    if (! timing->isMouseButtonDown())
        timing->setValue (js::isNullish (js::get (a, "off")) ? 0.0 : js::toNumber (a, "off"), juce::dontSendNotification);
    // the side panel is rebuilt when what it lists changes (not while a depth slider is dragged)
    juce::String key = js::get (a, "src").toString() + "|" + js::get (a, "band").toString() + "|" + juce::JSON::toString (js::get (a, "steps"), true) + "|"
                     + juce::JSON::toString (js::get (a, "trig"), true) + "|" + juce::JSON::toString (js::get (a, "chans"), true) + "|" + juce::String (js::toNumber (a, "xover"))
                     + "|" + juce::JSON::toString (js::get (a, "ap"), true) + js::get (a, "on").toString() + autopilotText;
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            key << js::get (c, "id").toString() << js::get (c, "name").toString() << js::get (c, "type").toString();
    if (key != builtFor && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        builtFor = key;
        rebuildSide();
    }
    resized();
    repaint();
    curve->repaint();
}

void SidechainView::rebuildSide()
{
    sideItems.clear();
    side.removeAllChildren();
    const auto& S = state.project();
    const auto a = asc();
    int y = 0;
    const int W = 300;
    const auto label = [&] (const juce::String& t, bool head, int h = 22)
    {
        auto l = std::make_unique<juce::Label> (juce::String(), t);
        l->setFont (head ? font (Face::interSemiBold, 13) : font (Face::interRegular, 12));
        l->setColour (juce::Label::textColourId, head ? colours::ink : colours::dim);
        l->setBounds (0, y, W, h);
        l->setMinimumHorizontalScale (1.0f);
        side.addAndMakeVisible (*l);
        sideItems.push_back (std::move (l));
        y += h;
    };
    const auto buttons = [&] (std::vector<std::tuple<juce::String, bool, std::function<void()>>> bs, int h = 26)
    {
        int x = 0;
        for (auto& [t, on, f] : bs)
        {
            auto b = std::make_unique<juce::TextButton> (t);
            const int w = juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 12), t) + 20;
            if (x + w > W)
            {
                x = 0;
                y += h + 4;
            }
            b->setBounds (x, y, w, h);
            b->setToggleState (on, juce::dontSendNotification);
            b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
            b->onClick = f;
            side.addAndMakeVisible (*b);
            sideItems.push_back (std::move (b));
            x += w + 4;
        }
        y += h + 6;
    };
    // Autopilot
    const auto ap = js::get (a, "ap");
    const bool apOn = js::truthy (js::get (ap, "on"));
    label ("Autopilot", true);
    buttons ({ { "Off", ! apOn, [this] { change ([] (juce::var& x) { js::set (js::get (x, "ap"), "on", false); }); } },
               { "On", apOn, [this] { change ([] (juce::var& x) { js::set (js::get (x, "ap"), "on", true); }); if (onListen) onListen(); } } });
    if (apOn)
    {
        const auto feel = js::get (ap, "feel").toString().isEmpty() ? juce::String ("groove") : js::get (ap, "feel").toString();
        buttons ({ { "Clean", feel == "clean", [this] { change ([] (juce::var& x) { js::set (js::get (x, "ap"), "feel", "clean"); }); if (onListen) onListen(); } },
                   { "Groove", feel == "groove", [this] { change ([] (juce::var& x) { js::set (js::get (x, "ap"), "feel", "groove"); }); if (onListen) onListen(); } },
                   { "Pump", feel == "pump", [this] { change ([] (juce::var& x) { js::set (js::get (x, "ap"), "feel", "pump"); }); if (onListen) onListen(); } } },
                 24);
    }
    label (! apOn ? juce::String ("Let it listen to your kick and channels and set the curve, length, split and every depth for you. It keeps them up to date as your beat changes.")
                  : ! js::truthy (js::get (a, "on")) ? juce::String ("Switch the sidechain on and autopilot sets it up.")
                  : autopilotText.isNotEmpty() ? autopilotText : juce::String ("About to listen..."),
           false, 64);
    {
        std::vector<std::tuple<juce::String, bool, std::function<void()>>> b;
        if (apOn)
            b.emplace_back ("Listen again", false, [this] { if (onListen) onListen(); });
        b.emplace_back ("Follow the song", false, [this] { if (onSongDepth) onSongDepth(); });
        const auto lk = js::get (ap, "locks");
        const auto* lc = js::get (lk, "chans").getDynamicObject();
        if (apOn && (js::truthy (js::get (lk, "shape")) || js::truthy (js::get (lk, "xover")) || (lc != nullptr && ! lc->getProperties().isEmpty())))
            b.emplace_back ("Hand back", false, [this]
            {
                change ([] (juce::var& x)
                {
                    auto locks = js::object();
                    js::set (locks, "chans", js::object());
                    js::set (js::get (x, "ap"), "locks", locks);
                });
                if (onListen)
                    onListen();
            });
        buttons (b, 24);
    }
    y += 6;
    // Trigger
    const auto src = js::get (a, "src").toString();
    label ("Trigger", true);
    buttons ({ { "Kick", src == "auto", [this] { change ([] (juce::var& x) { js::set (x, "src", "auto"); }); } },
               { "Channels", src == "chans", [this] { change ([] (juce::var& x) { js::set (x, "src", "chans"); }); } },
               { "Rhythm", src == "rhythm", [this] { change ([] (juce::var& x) { js::set (x, "src", "rhythm"); }); } } });
    if (src == "chans")
    {
        std::vector<std::tuple<juce::String, bool, std::function<void()>>> chips;
        juce::StringArray trig;
        if (auto* t = js::get (a, "trig").getArray())
            for (auto& x : *t)
                trig.add (x.toString());
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
            {
                const auto id = js::get (c, "id").toString();
                chips.emplace_back (js::get (c, "name").toString(), trig.contains (id), [this, id]
                {
                    change ([id] (juce::var& x)
                    {
                        auto* t = js::get (x, "trig").getArray();
                        if (t->contains (id))
                            t->removeFirstMatchingValue (id);
                        else
                            t->add (id);
                    });
                });
            }
        buttons (chips, 24);
        label (trig.isEmpty() ? "Pick one or more channels to trigger it." : "Every hit on these channels makes the others duck.", false, 34);
    }
    else if (src == "rhythm")
    {
        // the 16 steps: click for a dip, right-click for a soft one
        std::vector<std::tuple<juce::String, bool, std::function<void()>>> steps;
        for (int i = 0; i < 16; ++i)
        {
            const double v = js::toNumber (js::get (a, "steps")[i]);
            steps.emplace_back (v >= .99 ? "x" : v > 0 ? "o" : "-", v > 0, [this, i]
            {
                const bool soft = juce::ModifierKeys::currentModifiers.isShiftDown();
                change ([i, soft] (juce::var& x)
                {
                    auto* st = js::get (x, "steps").getArray();
                    const double v0 = js::toNumber (st->getReference (i));
                    st->set (i, soft ? (v0 == .5 ? 0.0 : .5) : (v0 > 0 ? 0.0 : 1.0));
                });
            });
        }
        buttons (steps, 24);
        buttons ({ { "Beats", false, [this] { change ([] (juce::var& x) { js::set (x, "steps", rhythmOf ("x---x---x---x---")); }); } },
                   { "Offbeats", false, [this] { change ([] (juce::var& x) { js::set (x, "steps", rhythmOf ("--x---x---x---x-")); }); } },
                   { "8ths", false, [this] { change ([] (juce::var& x) { js::set (x, "steps", rhythmOf ("x-x-x-x-x-x-x-x-")); }); } },
                   { "16ths", false, [this] { change ([] (juce::var& x) { js::set (x, "steps", rhythmOf ("xxxxxxxxxxxxxxxx")); }); } },
                   { "Clear", false, [this] { change ([] (juce::var& x) { js::set (x, "steps", rhythmOf ("----------------")); }); } } },
                 24);
        label ("Click a step for a dip, Shift-click for a soft one.", false);
    }
    else
    {
        juce::StringArray kicks;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (model::isKick (c))
                    kicks.add (js::get (c, "name").toString());
        label (kicks.isEmpty() ? "No kick yet, so it pumps on every beat. Add a kick to follow it." : "Every hit on " + kicks.joinIntoString (" and ") + ".", false, 34);
    }
    y += 6;
    // Ducks: each candidate's switch and depth
    label ("Ducks", true);
    buttons ({ { "Smart", false, [this]
                 {
                     // B.ascSmart: a depth from what each channel is
                     static const std::map<juce::String, double> smart { { "808s", 1 }, { "Bass", 1 }, { "Pads", .8 }, { "Strings & Brass", .75 }, { "Chords & Stabs", .75 },
                                                                         { "Keys", .6 }, { "Plucks", .55 }, { "Mallets & Bells", .5 }, { "Leads", .5 }, { "Vox", .4 }, { "FX", .5 } };
                     change ([this] (juce::var& x)
                     {
                         auto chans = js::object();
                         for (auto& c : model::ascCandidates (state.project(), x))
                         {
                             const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString());
                             auto o = js::object();
                             if (js::get (c, "type").toString() == "vocal")
                                 js::set (o, "depth", .35), js::set (o, "on", true);
                             else if (s != nullptr && smart.count (s->cat) != 0)
                                 js::set (o, "depth", smart.at (s->cat)), js::set (o, "on", true);
                             else
                                 js::set (o, "on", false);
                             js::set (chans, js::get (c, "id").toString(), o);
                         }
                         js::set (x, "chans", chans);
                     });
                 } },
               { "All", false, [this]
                 {
                     change ([this] (juce::var& x)
                     {
                         auto chans = js::object();
                         for (auto& c : model::ascCandidates (state.project(), x))
                         {
                             auto o = js::object();
                             js::set (o, "on", ! model::isDrum (c));
                             js::set (o, "depth", 1.0);
                             js::set (chans, js::get (c, "id").toString(), o);
                         }
                         js::set (x, "chans", chans);
                     });
                 } } },
             24);
    auto cand = model::ascCandidates (S, a);
    std::stable_sort (cand.begin(), cand.end(), [] (const juce::var& x, const juce::var& z) { return ! model::isDrum (x) && model::isDrum (z); });
    for (auto& c : cand)
    {
        const auto id = js::get (c, "id").toString();
        const bool ownDuck = js::truthy (js::get (js::get (c, "duck"), "src"));
        const bool in = model::ascIn (a, c) && ! ownDuck;
        auto chip = std::make_unique<juce::TextButton> (js::get (c, "name").toString());
        chip->setBounds (0, y, 110, 24);
        chip->setToggleState (in, juce::dontSendNotification);
        chip->setColour (juce::TextButton::buttonOnColourId, hex (js::get (c, "color").toString()).withAlpha (.45f));
        chip->setTooltip (ownDuck ? "Has its own sidechain in the mixer, which it keeps" : in ? "Ducks: click to leave it out" : "Left out: click to duck it too");
        chip->setEnabled (! ownDuck);
        chip->onClick = [this, id, in]
        {
            change ([this, id, in] (juce::var& x)
            {
                auto o = js::get (js::get (x, "chans"), id);
                if (! o.isObject())
                    o = js::object();
                js::set (o, "on", ! in);
                js::set (js::get (x, "chans"), id, o);
                own (x, "chan", id);
            });
        };
        side.addAndMakeVisible (*chip);
        auto sl = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
        sl->setRange (0, 100, 1);
        sl->setValue (std::round (model::ascDepth (a, c) * 100), juce::dontSendNotification);
        sl->setEnabled (in);
        sl->setBounds (116, y, 130, 24);
        sl->setTooltip (js::get (c, "name").toString() + " depth");
        sl->onValueChange = [this, id, s = sl.get()]
        {
            const double v = s->getValue() / 100;
            change ([this, id, v] (juce::var& x)
            {
                auto o = js::get (js::get (x, "chans"), id);
                if (! o.isObject())
                    o = js::object();
                js::set (o, "depth", v);
                js::set (js::get (x, "chans"), id, o);
                own (x, "chan", id);
            }, true);
        };
        auto val = std::make_unique<juce::Label> (juce::String(), in ? juce::String (juce::roundToInt (model::ascDepth (a, c) * 100)) + "%" : ownDuck ? juce::String ("own") : juce::String ("off"));
        val->setFont (font (Face::interMedium, 12));
        val->setColour (juce::Label::textColourId, colours::ink);
        val->setBounds (250, y, 50, 24);
        side.addAndMakeVisible (*sl);
        side.addAndMakeVisible (*val);
        sideItems.push_back (std::move (chip));
        sideItems.push_back (std::move (sl));
        sideItems.push_back (std::move (val));
        y += 28;
    }
    y += 6;
    // Band
    const auto band = js::get (a, "band").toString();
    label ("Band", true);
    buttons ({ { "Full", band == "full" || band.isEmpty(), [this] { change ([] (juce::var& x) { js::set (x, "band", "full"); }); } },
               { "Lows only", band == "low", [this] { change ([] (juce::var& x) { js::set (x, "band", "low"); }); } },
               { "Highs only", band == "high", [this] { change ([] (juce::var& x) { js::set (x, "band", "high"); }); } } });
    if (band == "low" || band == "high")
    {
        const double f = js::toNumber (a, "xover");
        auto sl = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
        sl->setRange (0, 1000, 1);
        sl->setValue (std::round (std::log (f / 40) / std::log (4000.0 / 40) * 1000), juce::dontSendNotification);
        sl->setBounds (0, y, 220, 24);
        sl->setTooltip ("Crossover frequency");
        auto val = std::make_unique<juce::Label> (juce::String(), juce::String (juce::roundToInt (f)) + " Hz");
        val->setBounds (226, y, 70, 24);
        val->setColour (juce::Label::textColourId, colours::ink);
        sl->onValueChange = [this, s = sl.get(), v = val.get()]
        {
            const double hz = std::round (40 * std::pow (4000.0 / 40, s->getValue() / 1000));
            v->setText (juce::String (juce::roundToInt (hz)) + " Hz", juce::dontSendNotification);
            change ([this, hz] (juce::var& x) { js::set (x, "xover", hz); own (x, "xover"); }, true);
        };
        side.addAndMakeVisible (*sl);
        side.addAndMakeVisible (*val);
        sideItems.push_back (std::move (sl));
        sideItems.push_back (std::move (val));
        y += 30;
        label (band == "low" ? "Only the part below " + juce::String (juce::roundToInt (f)) + " Hz dips, so the kick gets room and the rest stays full."
                             : "Only the part above " + juce::String (juce::roundToInt (f)) + " Hz dips.",
               false, 34);
    }
    side.setSize (W, y + 10);
}

void SidechainView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    const auto a = asc();
    g.drawText (js::truthy (js::get (a, "on")) ? summary() : juce::String ("Off: switch it on to hear it in the song"), 12, 44, getWidth() - 360, 18,
                juce::Justification::centredLeft, true);
    g.drawText ("Depth", depth->getX() - 6, depth->getBottom(), depth->getWidth() + 12, 14, juce::Justification::centred, false);
    g.drawText (dB (js::toNumber (a, "amt")), depth->getRight() + 4, depth->getY() + 8, 70, 16, juce::Justification::centredLeft, false);
    g.drawText ("Timing", timing->getX() - 6, timing->getBottom(), timing->getWidth() + 12, 14, juce::Justification::centred, false);
    const double ms = js::toNumber (a, "len") * 60 / js::toNumber (state.project(), "bpm") / 4 * 1000;
    g.drawText (juce::String (juce::roundToInt (ms)) + " ms", lenBox.getRight() + 6, lenBox.getY(), 60, lenBox.getHeight(), juce::Justification::centredLeft, false);
}

void SidechainView::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (28);
    offBtn.setBounds (top.removeFromLeft (46));
    onBtn.setBounds (top.removeFromLeft (46));
    top.removeFromLeft (10);
    preset.setBounds (top.removeFromLeft (200));
    top.removeFromLeft (6);
    savePreset.setBounds (top.removeFromLeft (70));
    if (delPreset.isVisible())
    {
        top.removeFromLeft (4);
        delPreset.setBounds (top.removeFromLeft (64));
    }
    bypass.setBounds (top.removeFromRight (120));
    r.removeFromTop (28); // the summary line
    auto right = r.removeFromRight (320);
    sideView.setBounds (right.withTrimmedLeft (10));
    auto shapesRow = r.removeFromTop (28);
    for (auto* b : shapeBtns)
    {
        b->setBounds (shapesRow.removeFromLeft (56).reduced (1, 0));
    }
    shapesRow.removeFromLeft (6);
    flip.setBounds (shapesRow.removeFromLeft (70));
    shapesRow.removeFromLeft (4);
    snapBtn.setBounds (shapesRow.removeFromLeft (56));
    r.removeFromTop (6);
    auto controls = r.removeFromBottom (64);
    curve->setBounds (r);
    controls.removeFromTop (8);
    depth->setBounds (controls.removeFromLeft (44).removeFromTop (40));
    controls.removeFromLeft (80);
    lenBox.setBounds (controls.removeFromLeft (130).removeFromTop (28));
    controls.removeFromLeft (66);
    fit.setBounds (controls.removeFromLeft (90).removeFromTop (28));
    controls.removeFromLeft (14);
    timing->setBounds (controls.removeFromLeft (44).removeFromTop (40));
    controls.removeFromLeft (14);
    velBtn.setBounds (controls.removeFromLeft (120).removeFromTop (28));
}
} // namespace bb::ui
