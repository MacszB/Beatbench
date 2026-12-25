#include "ui/SidechainView.h"

#include "ui/Guide.h"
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
// how far a ducking channel is down right now
class GrBar final : public juce::Component
{
public:
    float level = 0;
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff232832));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 1.5f);
        if (level > 0)
        {
            g.setColour (juce::Colour (0xff52e0c4));
            g.fillRoundedRectangle (getLocalBounds().toFloat().withWidth (getWidth() * std::min (1.0f, level)), 1.5f);
        }
    }
};
// a small row component for the side panel
class Row final : public juce::Component
{
public:
    explicit Row (int h) { setSize (100, h); }
};
} // namespace

// ---------------------------------------------------------------------------
// The curve: volume (up) over the dip's length (across).
class SidechainView::Curve final : public juce::Component, public juce::SettableTooltipClient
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
        // sidechain.js: what you hear (the curve scaled by the depth) filled below its own accent line, the
        // shape you edit as a light line over it, and the depth as a dashed line when it isn't 100%
        const auto p = pts();
        const double amt = js::toNumber (a, "amt");
        const bool on = js::truthy (js::get (a, "on"));
        const auto acc = mint;
        juce::Path shape, heard;
        for (int i = 0; i <= 400; ++i)
        {
            const double x = i / 400.0, y = model::ascCurve (p, x);
            const auto pt = toXY (x, y), real = toXY (x, 1 - amt * (1 - y));
            if (i == 0)
            {
                shape.startNewSubPath (pt);
                heard.startNewSubPath (real);
            }
            else
            {
                shape.lineTo (pt);
                heard.lineTo (real);
            }
        }
        auto fill = heard;
        fill.lineTo (toXY (1, 0));
        fill.lineTo (toXY (0, 0));
        fill.closeSubPath();
        const float k = on ? 1.0f : .45f;
        g.setGradientFill (juce::ColourGradient (acc.withAlpha (.30f * k), 0, r.getY(), acc.withAlpha (.06f * k), 0, r.getBottom(), false));
        g.fillPath (fill);
        g.setColour (acc.withAlpha (.9f * k));
        g.strokePath (heard, juce::PathStrokeType (1.5f));
        if (amt < .995)
        {
            const float yd = toXY (0, 1 - amt).y;
            juce::Path dash, dashed;
            dash.startNewSubPath (r.getX(), yd);
            dash.lineTo (r.getRight(), yd);
            const float pattern[] { 4.0f, 4.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, dash, pattern, 2);
            g.setColour (juce::Colour (0x8cf0c66e));
            g.fillPath (dashed);
            g.setFont (font (Face::interSemiBold, 11));
            g.drawText ("depth " + juce::String (juce::roundToInt (amt * 100)) + "%", juce::Rectangle<float> (r.getRight() - 90, yd - 16, 84, 14), juce::Justification::centredRight, false);
        }
        g.setColour (on ? juce::Colour (0xffdfe3ea) : colours::dim);
        g.strokePath (shape, juce::PathStrokeType (2.0f));
        for (size_t i = 0; i < p.size(); ++i)
        {
            const auto pt = toXY (p[i][0], p[i][1]);
            g.setColour (static_cast<int> (i) == drag ? juce::Colours::white : juce::Colour (0xffdfe3ea));
            g.fillEllipse (pt.x - 5, pt.y - 5, 10, 10);
            g.setColour (juce::Colour (0xff14171c));
            g.drawEllipse (pt.x - 5, pt.y - 5, 10, 10, 2);
        }
        // (how to edit it is the hint while the mouse is over it: drawn here, it ran into the points)
    }

    void paintNow (juce::Graphics& g)
    {
        const auto a = owner.asc();
        const auto r = area();
        const auto p = pts();
        const double amt = js::toNumber (a, "amt");
        const bool on = js::truthy (js::get (a, "on"));
        // where it is right now (playing or previewing)
        const auto& L = owner.liveNow;
        const bool previewing = owner.isPreviewing && owner.isPreviewing();
        if (L.valid && (on || previewing))
        {
            const auto dot = toXY (L.phase, 1 - amt * L.lvl * (1 - model::ascCurve (p, L.phase)));
            g.setColour (juce::Colours::white.withAlpha (.35f));
            g.fillRect (juce::Rectangle<float> (std::round (dot.x), r.getY(), 1.0f, r.getHeight()));
            g.setColour (mint.withAlpha (.45f));
            g.fillEllipse (dot.x - 9, dot.y - 9, 18, 18);
            g.setColour (juce::Colours::white);
            g.fillEllipse (dot.x - 5, dot.y - 5, 10, 10);
        }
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
    layer = LayerCache::on (*this, [this] (juce::Graphics& g)
    {
        if (g.reduceClipRegion (curve->getBounds()))
        {
            g.setOrigin (curve->getPosition());
            static_cast<Curve&> (*curve).paintNow (g);
        }
    });
    curve->setTooltip ("The dip after each hit: drag the points; double-click adds one, right-click removes it, Shift-drag a segment bends it");
    addAndMakeVisible (*curve);
    previewBtn.setButtonText (juce::String::fromUTF8 ("\xe2\x96\xb6 Preview"));
    startTimerHz (30);
    guide (onBtn, "sc-on");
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
    previewBtn.setTooltip ("Play a kick and a held chord through these settings, without the song, so you can shape the curve by ear (stops when the song plays)");
    previewBtn.setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    previewBtn.onClick = [this]
    {
        if (onPreview)
            onPreview (! (isPreviewing && isPreviewing()));
    };
    bypass.onStateChange = [this]
    {
        static bool was = false;
        const bool down = bypass.isDown();
        bypassDown = down;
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
        // sidechain.js ascFit: the length to the usual gap between hits
        auto probe = asc();
        if (model::ascFit (state.project(), probe) == 0)
        {
            if (onToast)
                onToast ("No hits to fit to");
            return;
        }
        change ([this] (juce::var& x) { model::ascFit (state.project(), x); }, false, true);
    };
    velBtn.setTooltip ("Softer hits duck less, harder hits more");
    velBtn.onClick = [this] { change ([] (juce::var& a) { js::set (a, "vel", ! js::truthy (js::get (a, "vel"))); }); };
    depth = std::make_unique<Knob> (0.0, 1.0, .6, "Sidechain depth");
    depth->onValueChange = [this] { const double v = depth->getValue(); change ([v] (juce::var& a) { js::set (a, "amt", v); }, true); };
    timing = std::make_unique<Knob> (-.04, .04, 0.0, "Sidechain timing: early ducks before the hit, late after it");
    timing->setKey ("ascoff");
    timing->onValueChange = [this] { const double v = timing->getValue(); change ([v] (juce::var& a) { js::set (a, "off", v); }, true); };
    for (auto* b : { &onBtn, &offBtn, &snapBtn, &velBtn })
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    for (auto* b : shapeBtns)
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    for (auto* c : std::initializer_list<juce::Component*> { &onBtn, &offBtn, &preset, &savePreset, &delPreset, &bypass, &previewBtn, &flip, &snapBtn, &lenBox, &fit, &velBtn, depth.get(), timing.get() })
        addAndMakeVisible (c);
    addChildComponent (moreBtn);
    moreBtn.setClickingTogglesState (true);
    moreBtn.setTooltip ("Autopilot, trigger, channels and the rest; press again for the curve");
    moreBtn.setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
    moreBtn.onClick = [this] { resized(); repaint(); };
    sideView.setViewedComponent (&side, false);
    sideView.setScrollBarsShown (true, false);
    addAndMakeVisible (sideView);
    refresh();
}

SidechainView::~SidechainView() { stopTimer(); }

double SidechainView::reduction() const
{
    // sidechain.js red(): depth x level x how far the curve is down
    const auto a = asc();
    const bool previewing = isPreviewing && isPreviewing();
    if (! liveNow.valid || ! (js::truthy (js::get (a, "on")) || previewing) || bypassDown)
        return 0;
    return js::toNumber (a, "amt") * liveNow.lvl * (1 - model::ascCurve (model::curvePoints (js::get (a, "curve")), liveNow.phase));
}

void SidechainView::timerCallback()
{
    if (! isShowing())
        return;
    const bool previewing = isPreviewing && isPreviewing();
    if (previewing != wasPreviewing)
    {
        wasPreviewing = previewing;
        previewBtn.setButtonText (previewing ? juce::String::fromUTF8 ("\xe2\x96\xa0 Stop preview") : juce::String::fromUTF8 ("\xe2\x96\xb6 Preview"));
        previewBtn.setToggleState (previewing, juce::dontSendNotification);
    }
    liveNow = live ? live() : Live();
    if (! liveNow.valid && ! wasLive)
        return;
    wasLive = liveNow.valid;
    layer->moved (curve->getBounds());
    // the bars: each target's depth times the reduction
    const auto a = asc();
    const double red = reduction();
    juce::StringArray targets;
    for (auto& c : model::ascTargets (state.project(), a))
        targets.add (js::get (c, "id").toString());
    for (auto& [id, comp] : grBars)
        if (auto* b = dynamic_cast<GrBar*> (comp))
        {
            const auto ch = model::chan (state.project(), id);
            const float v = targets.contains (id) ? static_cast<float> (std::min (1.0, red * model::ascDepth (a, ch))) : 0.0f;
            if (std::abs (v - b->level) > .002f)
            {
                b->level = v;
                b->repaint();
            }
        }
    // the rhythm grid's step
    const int st = liveNow.valid ? liveNow.step : -1;
    if (st != lastStep)
    {
        lastStep = st;
        for (int i = 0; i < static_cast<int> (stepBtns.size()); ++i)
        {
            stepBtns[static_cast<size_t> (i)]->setColour (juce::TextButton::buttonColourId, i == st ? juce::Colour (0xff3a4250) : juce::Colour (0xff262b34));
            stepBtns[static_cast<size_t> (i)]->repaint();
        }
    }
}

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
    model::ascOwn (a, kind, id);
}

juce::Array<juce::var> SidechainView::allPresets() const
{
    auto out = model::ascPresets();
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
        model::ascApply (a, p);
        js::set (a, "on", true);
    });
}

juce::String SidechainView::summary() const
{
    return model::ascSummary (state.project());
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
            mine = id > model::ascPresets().size();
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
    grBars.clear();
    stepBtns.clear();
    lastStep = -1;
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
            x += w + 1; // (one group: the buttons join)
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
        const auto first = sideItems.size();
        buttons (steps, 24);
        for (auto k = first; k < sideItems.size(); ++k)
            if (auto* b = dynamic_cast<juce::TextButton*> (sideItems[k].get()))
                stepBtns.push_back (b);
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
                     change ([this] (juce::var& x) { model::ascSmart (state.project(), x); });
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
        auto bar = std::make_unique<GrBar>();
        bar->setBounds (0, y + 25, 246, 3);
        side.addAndMakeVisible (*bar);
        grBars.emplace_back (id, bar.get());
        sideItems.push_back (std::move (chip));
        sideItems.push_back (std::move (sl));
        sideItems.push_back (std::move (val));
        sideItems.push_back (std::move (bar));
        y += 32;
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
    if (sideView.isVisible() && ! sideView.getBounds().isEmpty())
        drawCard (g, sideView.getBounds().expanded (8, 6)); // the side panel on a card, as in Settings
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    const auto a = asc();
    g.drawText (js::truthy (js::get (a, "on")) ? summary() : juce::String ("Off: switch it on to hear it in the song"), 12, narrow ? 78 : 44, getWidth() - (narrow ? 24 : 360), 18,
                juce::Justification::centredLeft, true);
    if (! depth->isVisible())
        return;
    g.drawText ("Depth", depth->getX() - 6, depth->getBottom(), depth->getWidth() + 12, 14, juce::Justification::centred, false);
    g.drawText (dB (js::toNumber (a, "amt")), depth->getRight() + 4, depth->getY() + 8, 70, 16, juce::Justification::centredLeft, false);
    g.drawText ("Timing", timing->getX() - 6, timing->getBottom(), timing->getWidth() + 12, 14, juce::Justification::centred, false);
    const double ms = js::toNumber (a, "len") * 60 / js::toNumber (state.project(), "bpm") / 4 * 1000;
    g.drawText (juce::String (juce::roundToInt (ms)) + " ms", lenBox.getRight() + 6, lenBox.getY(), 60, lenBox.getHeight(), juce::Justification::centredLeft, false);
}

// a narrow window has no room for the curve and the side panel together: More settings switches between them
void SidechainView::resizedNarrow()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (28);
    offBtn.setBounds (top.removeFromLeft (46));
    onBtn.setBounds (top.removeFromLeft (46));
    top.removeFromLeft (10);
    if (delPreset.isVisible())
    {
        delPreset.setBounds (top.removeFromRight (64));
        top.removeFromRight (4);
    }
    savePreset.setBounds (top.removeFromRight (70));
    top.removeFromRight (6);
    preset.setBounds (top.removeFromLeft (200));
    r.removeFromTop (6);
    auto second = r.removeFromTop (28);
    previewBtn.setBounds (second.removeFromLeft (90));
    second.removeFromLeft (6);
    bypass.setBounds (second.removeFromLeft (120));
    moreBtn.setBounds (second.removeFromRight (120));
    r.removeFromTop (28); // the summary line
    if (sideView.isVisible())
    {
        sideView.setBounds (r.reduced (8, 6));
        return;
    }
    // the rest flows onto as many rows as it needs
    const auto flow = [] (juce::Rectangle<int> area, int rowH, const std::vector<std::pair<juce::Component*, juce::Rectangle<int>>>& items, bool place)
    {
        int x = 0, y = 0;
        for (auto& [c, size] : items) // (size: the control's width and height, x: room for its label after it)
        {
            if (x > 0 && x + size.getWidth() + size.getX() > area.getWidth())
            {
                x = 0;
                y += rowH;
            }
            if (place)
                c->setBounds (area.getX() + x, area.getY() + y, size.getWidth(), size.getHeight());
            x += size.getWidth() + size.getX() + 6;
        }
        return y + rowH;
    };
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> shapeItems, controls;
    for (auto* b : shapeBtns)
        shapeItems.push_back ({ b, { 0, 0, std::max (48, juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 14), b->getButtonText()) + 20), 28 } });
    shapeItems.push_back ({ &flip, { 0, 0, 70, 28 } });
    shapeItems.push_back ({ &snapBtn, { 0, 0, 56, 28 } });
    controls = { { depth.get(), { 78, 0, 44, 40 } }, { timing.get(), { 14, 0, 44, 40 } }, { &lenBox, { 62, 0, 120, 28 } }, { &fit, { 0, 0, 90, 28 } }, { &velBtn, { 0, 0, 120, 28 } } };
    flow (r.removeFromTop (flow (r, 32, shapeItems, false)), 32, shapeItems, true);
    auto bottom = r.removeFromBottom (flow (r, 58, controls, false) + 4);
    flow (bottom.withTrimmedTop (6).translated (4, 0), 58, controls, true);
    curve->setBounds (r);
}

void SidechainView::resized()
{
    narrow = getWidth() < 900;
    const bool more = narrow && moreBtn.getToggleState();
    moreBtn.setVisible (narrow);
    sideView.setVisible (! narrow || more);
    for (auto* c : std::initializer_list<juce::Component*> { curve.get(), &flip, &snapBtn, &lenBox, &fit, &velBtn, depth.get(), timing.get() })
        c->setVisible (! more);
    for (auto* b : shapeBtns)
        b->setVisible (! more);
    if (narrow)
        return resizedNarrow();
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
    top.removeFromRight (6);
    previewBtn.setBounds (top.removeFromRight (120));
    r.removeFromTop (28); // the summary line
    auto right = r.removeFromRight (320);
    sideView.setBounds (right.withTrimmedLeft (10));
    auto shapesRow = r.removeFromTop (28);
    for (auto* b : shapeBtns)
    {
        // as wide as its word needs (never squeezed)
        const int w = std::max (48, juce::GlyphArrangement::getStringWidthInt (font (Face::interMedium, 14), b->getButtonText()) + 20);
        b->setBounds (shapesRow.removeFromLeft (w).reduced (1, 0));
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
