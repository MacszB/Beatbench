#include "ui/MixerView.h"
#include "model/PatternMix.h"

#include "model/EffectPlaces.h"
#include "model/JsValue.h"
#include "model/Lookup.h"
#include "model/Project.h"
#include "model/Sidechain.h"
#include "dsp/VocalDsp.h"
#include "ui/Guide.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
} // namespace

MixerView::MixerView (model::ProjectState& st) : state (st)
{
    layer = LayerCache::on (*this, [this] (juce::Graphics& g) { paintMoving (g); });
    addBtn.setTooltip ("Puts a plug-in effect on the sound that is picked, and on nothing else");
    addBtn.onClick = [this] { if (onAddEffect) onAddEffect (strip (selected), addBtn.getScreenBounds()); };
    addAndMakeVisible (addBtn);
    plugView.setViewedComponent (&plugs, false);
    plugView.setScrollBarsShown (true, false);
    addAndMakeVisible (plugView);
    shareMix.setTooltip ("The knobs and plug-ins below change this sound in every pattern (except where it has settings of its own)");
    ownMix.setTooltip ("The knobs and plug-ins below change this sound in the open pattern only. They start as a copy of how it is now");
    shareMix.onClick = [this] { if (onOwnMix && strip (selected) != selected) onOwnMix (selected, false); };
    ownMix.onClick = [this] { if (onOwnMix && strip (selected) == selected) onOwnMix (selected, true); };
    for (auto* b : { &shareMix, &ownMix })
    {
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5fd6bd).withAlpha (.45f));
        addChildComponent (b);
    }
    finishBtn.setTooltip ("Listens to your song, balances the channels and masters it, as loud as released songs");
    finishBtn.onClick = [this] { if (onFinish) onFinish(); };
    addChildComponent (finishBtn);
    clipMode.addItem ("Out (no clipper)", 1);
    clipMode.addItem ("Soft clip", 2);
    clipMode.addItem ("Hard clip", 3);
    clipMode.setTooltip ("Master clipper: soft rounds the peaks, hard cuts them");
    clipMode.onChange = [this]
    {
        static const char* modes[] = { "off", "soft", "hard" };
        state.commit();
        auto& S = state.project();
        auto clip = js::get (S, "clip");
        if (! clip.isObject())
        {
            clip = js::object();
            js::set (S, "clip", clip);
        }
        js::set (clip, "mode", modes[clipMode.getSelectedId() - 1]);
        state.changed();
    };
    addChildComponent (clipMode);
    // a channel's own sidechain (rack.js setDuck): the source, amount and release
    duckSrc.setTooltip ("Dips this channel every time the source plays");
    duckSrc.onChange = [this]
    {
        const auto ch = model::chan (state.project(), selected);
        if (! js::truthy (ch))
            return;
        const int i = duckSrc.getSelectedId() - 2;
        auto* chans = js::get (state.project(), "channels").getArray();
        juce::String src;
        int n = 0;
        for (auto& c : *chans)
            if (js::get (c, "id") != js::get (ch, "id") && n++ == i)
                src = js::get (c, "id").toString();
        state.commit();
        auto its = mixHere (selected);
        model::setDuck (its, src, std::nullopt, std::nullopt);
        state.changed();
        if (onToast)
            onToast (src.isNotEmpty() ? js::get (ch, "name").toString() + " ducks when " + js::get (model::chan (state.project(), src), "name").toString() + " plays" : juce::String ("Sidechain off"));
    };
    damt = std::make_unique<Knob> (0.0, 1.0, .7, "Duck amount");
    drel = std::make_unique<Knob> (.04, .6, .22, "Duck release");
    drel->setKey ("drel");
    for (auto* k : { damt.get(), drel.get() })
        k->onValueChange = [this, k]
        {
            auto ch = mixHere (selected);
            if (! js::truthy (ch) || ! js::truthy (js::get (ch, "duck")))
                return;
            state.beginGesture();
            js::set (js::get (ch, "duck"), k == damt.get() ? "amt" : "rel", k->getValue());
            state.changed();
        };
    // the automatic sidechain (rack.js ascBox), with the master
    ascOff.onClick = [this] { setAsc ([] (juce::var& a) { js::set (a, "on", false); }); };
    ascOn.onClick = [this] { setAsc ([] (juce::var& a) { js::set (a, "on", true); }); };
    for (auto* b : { &ascOff, &ascOn })
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5fd6bd).withAlpha (.45f));
    ascPreset.setTooltip ("A starting point for the dip's shape and length");
    ascPreset.onChange = [this]
    {
        auto all = model::ascPresets();
        if (userAscPresets)
            all.addArray (userAscPresets());
        const int i = ascPreset.getSelectedId() - 1;
        if (i < 0 || i >= all.size())
            return;
        const auto p = all[i];
        setAsc ([p] (juce::var& a)
        {
            model::ascApply (a, p);
            js::set (a, "on", true);
            model::ascOwn (a, "shape");
        });
    };
    ascDepth = std::make_unique<Knob> (0.0, 1.0, .6, "Sidechain depth");
    ascDepth->onValueChange = [this]
    {
        state.beginGesture();
        js::set (model::ascEnsure (state.project()), "amt", ascDepth->getValue());
        state.changed();
    };
    ascEdit.setTooltip ("Draw the curve, pick the trigger, set each channel's depth, duck only the lows");
    ascEdit.onClick = [this] { if (onOpenSidechain) onOpenSidechain(); };
    ascInOut.onClick = [this]
    {
        // sidechain.js ascSetChan: in or out of the automatic sidechain (it becomes the user's choice)
        state.commit();
        auto a = model::ascEnsure (state.project());
        const auto ch = model::chan (state.project(), selected);
        const bool in = model::ascIn (a, ch);
        model::ascOwn (a, "chan", selected);
        if (! js::get (a, "chans").isObject())
            js::set (a, "chans", js::object());
        auto c = js::get (js::get (a, "chans"), selected);
        if (! c.isObject())
        {
            c = js::object();
            js::set (js::get (a, "chans"), selected, c);
        }
        js::set (c, "on", ! in);
        js::remove (c, "ap");
        state.changed();
    };
    openVocal.onClick = [this] { if (onOpenVocal) onOpenVocal (selected); };
    for (auto* c : std::initializer_list<juce::Component*> { &duckSrc, damt.get(), drel.get(), &ascOff, &ascOn, &ascPreset, ascDepth.get(), &ascEdit, &ascInOut, &openVocal })
        addChildComponent (c);
    guide (*this, "mix-strips");
    startTimerHz (30);
    refresh();
}

void MixerView::setAsc (const std::function<void (juce::var& a)>& f)
{
    state.commit();
    auto a = model::ascEnsure (state.project());
    f (a);
    state.changed();
    if (onToast)
        onToast (js::truthy (js::get (model::ascOf (state.project()), "on")) ? "Automatic sidechain on" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + model::ascSummary (state.project())
                                                                             : juce::String ("Automatic sidechain off"));
}

juce::String MixerView::strip (const juce::String& id) const { return id == "master" ? id : model::stripIn (state.project(), id); }
juce::var MixerView::mixHere (const juce::String& id) const { return model::mixOf (state.project(), strip (id)); }

void MixerView::set (const juce::String& id, const juce::String& key, double value)
{
    state.beginGesture();
    auto& S = state.project();
    if (key == "clipdrive")
    {
        if (! js::get (S, "clip").isObject())
            js::set (S, "clip", js::obj ({ { "mode", "off" }, { "drive", .3 } }));
        js::set (js::get (S, "clip"), "drive", value);
    }
    else if (id == "master")
        js::set (S, key, value);
    else
        js::set (mixHere (id), key, value);
    state.soundChanged (id != "master" && key == "vol" ? id : juce::String());
}

void MixerView::refresh()
{
    rebuild();
    rebuildFx();
    resized();
    repaint();
}

void MixerView::rebuild()
{
    juce::StringArray ids { "master" };
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            ids.add (js::get (c, "id").toString());
    if (! ids.contains (selected))
        selected = "master";
    // keep strips whose id still exists (a fader drag survives a refresh)
    std::vector<Strip> next;
    for (auto& id : ids)
    {
        auto it = std::find_if (strips.begin(), strips.end(), [&id] (const Strip& s) { return s.id == id; });
        Strip s;
        if (it != strips.end())
            s = std::move (*it);
        else
        {
            s.id = id;
            s.fader = std::make_unique<juce::Slider> (juce::Slider::LinearVertical, juce::Slider::NoTextBox);
            s.fader->setRange (0, id == "master" ? 1.2 : 1.0);
            s.fader->setDoubleClickReturnValue (true, id == "master" ? .85 : .8);
            // its value while dragging and in the hint, as a knob's (shell.js fmt: percent)
            s.fader->textFromValueFunction = [] (double v) { return ui::Knob::format ("vol", v); };
            s.fader->setPopupDisplayEnabled (true, true, nullptr);
            s.fader->onValueChange = [this, id, f = s.fader.get()] { set (id, id == "master" ? "master" : "vol", f->getValue()); };
            addAndMakeVisible (*s.fader);
            if (id != "master")
            {
                s.pan = std::make_unique<Knob> (-1.0, 1.0, 0.0, "Pan");
                s.pan->setKey ("pan");
                s.pan->onValueChange = [this, id, k = s.pan.get()] { set (id, "pan", k->getValue()); };
                addAndMakeVisible (*s.pan);
            }
        }
        const auto obj = id == "master" ? state.project() : model::chan (state.project(), id);
        s.fader->setValue (js::toNumber (mixHere (id), id == "master" ? "master" : "vol"), juce::dontSendNotification);
        s.fader->setTooltip ((id == "master" ? juce::String ("Master volume") : js::get (obj, "name").toString() + " volume") + ": drag, scroll or double-click to reset");
        if (s.pan != nullptr)
        {
            s.pan->setValue (js::toNumber (mixHere (id), "pan"), juce::dontSendNotification);
            s.pan->setTooltip (js::get (obj, "name").toString() + " pan");
        }
        // MIDI learn targets: channels by insert number
        const auto insert = juce::String (static_cast<int> (next.size()));
        s.fader->getProperties().set ("midiTarget", id == "master" ? juce::String ("master.vol") : "ch" + insert + ".vol");
        if (s.pan != nullptr)
            s.pan->getProperties().set ("midiTarget", "ch" + insert + ".pan");
        next.push_back (std::move (s));
    }
    for (auto& old : strips)
    {
        if (old.fader != nullptr)
            removeChildComponent (old.fader.get());
        if (old.pan != nullptr)
            removeChildComponent (old.pan.get());
    }
    strips = std::move (next);
}

void MixerView::rebuildFx()
{
    {
        const auto list = model::effectList (state.project(), strip (selected));
        plugs.setSize (std::max (1, plugView.getMaximumVisibleWidth()), std::max (1, (list.isArray() ? list.size() : 0) * PlugList::rowH));
        plugs.repaint();
    }

    // the selected strip's effects (rack.js fx): rebuilt when the selection changes, else only updated
    auto& S = state.project();
    const bool master = selected == "master";
    const auto obj = master ? S : model::chan (S, selected);
    const auto its = mixHere (selected); // (obj: the channel itself; its: how it is mixed in the open pattern)
    const bool vocal = js::get (obj, "type").toString() == "vocal";
    {
        const bool own = strip (selected) != selected;
        ownMix.setButtonText ("Only " + js::get (model::curPat (S), "name").toString());
        shareMix.setToggleState (! own, juce::dontSendNotification);
        ownMix.setToggleState (own, juce::dontSendNotification);
        for (auto* b : { &shareMix, &ownMix })
            b->setVisible (! master && model::canOwnMix (obj));
    }
    if (fxFor != strip (selected))
    {
        for (auto& f : fx)
            removeChildComponent (f.knob.get());
        fx.clear();
        fxFor = strip (selected);
        sm.clear();
        if (setTap)
            setTap (fxFor);
        struct Def { const char* key; const char* label; double min, max, def; };
        std::vector<Def> defs;
        if (master)
            defs = { { "master", "Volume", 0, 1.2, .85 }, { "mwid", "Width", 0, 2, 1 }, { "clipdrive", "Clip drive", 0, 1, .3 } };
        else
        {
            defs = { { "eq0", "Low", -12, 12, 0 }, { "eq1", "Mid", -12, 12, 0 }, { "eq2", "High", -12, 12, 0 }, { "drv", "Drive", 0, 1, 0 }, { "wid", "Width", 0, 1, 0 } };
            if (! vocal)
                defs.push_back ({ "tone", "Tone", 0, 1, .6 });
            for (const Def& d : { Def { "rev", "Reverb", 0, 1, .1 }, Def { "dly", "Delay", 0, 1, 0 }, Def { "pan", "Pan", -1, 1, 0 } })
                defs.push_back (d);
        }
        for (auto& d : defs)
        {
            FxKnob f { d.key, d.label, std::make_unique<Knob> (d.min, d.max, d.def, d.label) };
            f.knob->setKey (d.key);
            const auto key = juce::String (d.key);
            f.knob->onValueChange = [this, key, k = f.knob.get()]
            {
                if (key.startsWith ("eq"))
                {
                    // eq is an array [low, mid, high] on the channel
                    state.beginGesture();
                    auto eq = js::get (mixHere (selected), "eq");
                    if (auto* a = eq.getArray())
                        a->set (key.getLastCharacters (1).getIntValue(), k->getValue());
                    state.soundChanged();
                }
                else
                    set (selected, key, k->getValue());
            };
            addAndMakeVisible (*f.knob);
            fx.push_back (std::move (f));
        }
        // the sidechain source list: every other channel
        duckSrc.clear (juce::dontSendNotification);
        duckSrc.addItem ("Off", 1);
        int id = 2;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "id").toString() != selected)
                    duckSrc.addItem ("When " + js::get (c, "name").toString() + " plays", id++);
    }
    int insertNo = 0;
    if (auto* chans = js::get (S, "channels").getArray())
        insertNo = chans->indexOf (obj) + 1;
    for (auto& f : fx)
        f.knob->getProperties().set ("midiTarget", master ? (f.key == "master" ? juce::String ("master.vol") : f.key == "mwid" ? juce::String ("master.wid") : juce::String())
                                                          : "ch" + juce::String (insertNo) + "." + f.key);
    ascDepth->getProperties().set ("midiTarget", "asc.amt");
    for (auto& f : fx)
    {
        double v;
        if (f.key.startsWith ("eq"))
            v = js::toNumber (js::get (its, "eq")[f.key.getLastCharacters (1).getIntValue()]);
        else if (f.key == "clipdrive")
            v = js::isNullish (js::get (js::get (S, "clip"), "drive")) ? .3 : js::toNumber (js::get (S, "clip"), "drive");
        else
            v = js::isNullish (js::get (its, f.key)) ? f.knob->getDoubleClickReturnValue() : js::toNumber (its, f.key);
        f.knob->setValue (v, juce::dontSendNotification);
        f.knob->setTooltip ((master ? juce::String ("Master ") : js::get (obj, "name").toString() + " ") + f.label.toLowerCase());
    }
    // the side: a channel's sidechain, or the master's clipper and automatic sidechain
    clipMode.setVisible (master);
    finishBtn.setVisible (master);
    finishBtn.getProperties().set ("primary", true);
    const auto mode = js::get (js::get (S, "clip"), "mode").toString();
    clipMode.setSelectedId (mode == "soft" ? 2 : mode == "hard" ? 3 : 1, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &duckSrc, damt.get(), drel.get() })
        c->setVisible (! master);
    for (auto* c : std::initializer_list<juce::Component*> { &ascOff, &ascOn, &ascPreset, ascDepth.get(), &ascEdit })
        c->setVisible (master);
    const auto a = model::ascOf (S);
    const bool ascOnNow = js::truthy (js::get (a, "on"));
    if (! master)
    {
        const auto duck = js::get (its, "duck");
        const auto src = js::get (duck, "src").toString();
        int sel = 1, id = 2;
        if (auto* chans = js::get (S, "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "id").toString() != selected)
                {
                    if (js::get (c, "id").toString() == src)
                        sel = id;
                    ++id;
                }
        duckSrc.setSelectedId (sel, juce::dontSendNotification);
        damt->setValue (js::isNullish (js::get (duck, "amt")) ? .7 : js::toNumber (duck, "amt"), juce::dontSendNotification);
        drel->setValue (js::isNullish (js::get (duck, "rel")) ? .22 : js::toNumber (duck, "rel"), juce::dontSendNotification);
        damt->setEnabled (src.isNotEmpty());
        drel->setEnabled (src.isNotEmpty());
        // the automatic sidechain's line for this channel (rack.js ascLine)
        bool trigger = false;
        for (auto& c : model::ascSources (S, a))
            trigger = trigger || js::get (c, "id").toString() == selected;
        ascInOut.setVisible (ascOnNow && ! trigger && src.isEmpty());
        ascInOut.setButtonText (model::ascIn (a, obj) ? "Leave it out" : "Include it");
        openVocal.setVisible (vocal);
    }
    else
    {
        ascInOut.setVisible (false);
        openVocal.setVisible (false);
        ascOff.setToggleState (! ascOnNow, juce::dontSendNotification);
        ascOn.setToggleState (ascOnNow, juce::dontSendNotification);
        auto all = model::ascPresets();
        if (userAscPresets)
            all.addArray (userAscPresets());
        ascPreset.clear (juce::dontSendNotification);
        int sel = 0;
        for (int i = 0; i < all.size(); ++i)
        {
            ascPreset.addItem (js::get (all[i], "name").toString(), i + 1);
            if (js::get (all[i], "name").toString() == js::get (a, "preset").toString())
                sel = i + 1;
        }
        if (sel > 0)
            ascPreset.setSelectedId (sel, juce::dontSendNotification);
        else
            ascPreset.setText ("Custom", juce::dontSendNotification);
        ascDepth->setValue (js::toNumber (a, "amt"), juce::dontSendNotification);
    }
}

std::vector<juce::Rectangle<int>> MixerView::spotsFor (const juce::String& id, bool reveal)
{
    // a strip that isn't selected yet is what to click first
    const auto strip = [this] (const juce::String& s) -> std::vector<juce::Rectangle<int>>
    {
        for (size_t i = 0; i < strips.size(); ++i)
            if (strips[i].id == s)
                return { stripBounds (static_cast<int> (i)) };
        return {};
    };
    std::vector<juce::Rectangle<int>> out;
    if (id.startsWith ("mix-low:"))
    {
        const auto ch = id.fromFirstOccurrenceOf (":", false, false);
        if (selected != ch)
            out = strip (ch);
        else
            for (auto& f : fx)
                if (f.key == "eq0")
                    out = { f.knob->getBounds().expanded (12, 2).withTrimmedBottom (-16) };
    }
    else if (id == "mix-clip" || id == "mix-clipper")
        out = selected != "master" ? strip ("master") : std::vector<juce::Rectangle<int>> { clipMode.getBounds() };
    else if (id == "mix-fx")
        out = { juce::Rectangle<int> (eqBox.getX(), eqBox.getY(), sideArea.getX() - eqBox.getX() - 10, 246) };
    else if (id == "mix-sidechain" || id == "mix-autosc")
        out = { sideArea };
    if (reveal && ! out.empty())
        if (auto* v = findParentComponentOfClass<juce::Viewport>())
            if (! v->getViewArea().contains (out.front()))
                v->setViewPosition (std::max (0, out.front().getRight() + 20 - v->getViewWidth()), std::max (0, out.front().getBottom() + 20 - v->getViewHeight()));
    return out;
}

juce::Rectangle<int> MixerView::ledBounds (int i, bool solo) const
{
    const auto r = stripBounds (i);
    return { r.getCentreX() + (solo ? 4 : -18), r.getBottom() - slotsH - 24, 14, 14 };
}

void MixerView::resized()
{
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const auto r = stripBounds (static_cast<int> (i));
        if (strips[i].pan != nullptr)
            strips[i].pan->setBounds (r.getCentreX() - 14, r.getY() + 44, 28, 28);
        strips[i].fader->setBounds (r.getCentreX() - 2, r.getY() + 84, 32, r.getHeight() - 124 - slotsH);
    }
    // below the strips, on the card: what it is about and in which patterns; then its plug-ins, its EQ and knobs, and the side panel
    const int x0 = 16, y1 = stripH + 24 + 74, xk = x0 + 306;
    shareMix.setBounds (getWidth() - 16 - 320, stripH + 24 + 8, 156, 28);
    ownMix.setBounds (getWidth() - 16 - 160, stripH + 24 + 8, 160, 28);
    addBtn.setBounds (x0, y1 + 216, 288, 30);
    plugView.setBounds (x0, y1, 288, 210);
    plugs.setSize (std::max (1, 288 - (plugs.getHeight() > 210 ? plugView.getScrollBarThickness() : 0)), plugs.getHeight());
    eqBox = { xk, y1, 310, 96 };
    for (size_t i = 0; i < fx.size(); ++i)
        fx[i].knob->setBounds (xk + static_cast<int> (i % 5) * 64 + 14, y1 + 112 + static_cast<int> (i / 5) * 66, 36, 36);
    finishBtn.setBounds (xk, y1 + 190, 190, 30);
    sideArea = { xk + 5 * 64 + 16, y1 - 26, std::max (260, getWidth() - (xk + 5 * 64 + 16) - 16), 260 };
    const int sx = sideArea.getX(), sy = sideArea.getY() + 26;
    duckSrc.setBounds (sx + 90, sy - 2, 200, 26);
    damt->setBounds (sx + 14, sy + 34, 36, 36);
    drel->setBounds (sx + 78, sy + 34, 36, 36);
    ascInOut.setBounds (sx, sy + 150, 120, 24);
    openVocal.setBounds (sx, sy + 182, 180, 24);
    clipMode.setBounds (sx + 90, sy - 2, 170, 26);
    scopeBox = { sx, sy + 30, std::min (300, sideArea.getWidth()), 56 };
    const int ay = sy + 100;
    ascOff.setBounds (sx + 150, ay, 44, 24);
    ascOn.setBounds (sx + 196, ay, 44, 24);
    ascPreset.setBounds (sx, ay + 30, 170, 26);
    curveBox = { sx, ay + 62, 140, 40 };
    ascDepth->setBounds (sx + 160, ay + 62, 36, 36);
    ascEdit.setBounds (sx + 210, ay + 66, 70, 26);
}

// what moves while it plays, on top of the finished picture: the strips' meters, the spectrum and the master's scope
void MixerView::paintMoving (juce::Graphics& g)
{
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const bool master = strips[i].id == "master";
        const auto r = stripBounds (static_cast<int> (i)).toFloat();
        const auto m = juce::Rectangle<float> (r.getCentreX() - 20, r.getY() + 84, 10, r.getHeight() - 124 - slotsH);
        if (! g.clipRegionIntersects (m.getSmallestIntegerContainer()))
            continue;
        auto lv = shown.count (strips[i].id) != 0 ? shown[strips[i].id] : std::pair<float, float> {};
        if (master && ! meterOf && masterLevel)
            lv = { masterLevel(), masterLevel() };
        for (int side = 0; side < 2; ++side)
        {
            const float v = side == 0 ? lv.first : lv.second;
            const float level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (v, -60.0f) + 60) / 60);
            const auto bar = m.withWidth (4).withX (m.getX() + 1 + side * 5);
            juce::ColourGradient grad (juce::Colour (0xff4fcfb4), 0, m.getBottom(), colours::coral, 0, m.getY(), false);
            grad.addColour (.65, juce::Colour (0xff8fe0a0));
            grad.addColour (.82, colours::sun);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * level), 2);
        }
    }
    if (g.clipRegionIntersects (eqBox))
        paintSpectrum (g, eqBox.toFloat());
    if (selected == "master" && ! scope.empty() && g.clipRegionIntersects (scopeBox))
    {
        const auto& S = state.project();
        auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
        const auto accent = lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
        const float mid = static_cast<float> (scopeBox.getCentreY()), hh = static_cast<float> (scopeBox.getHeight()) / 2.0f * .9f;
        juce::Path p;
        float peak = 0;
        for (int x = 0; x < scopeBox.getWidth(); ++x)
        {
            const float v = scope[static_cast<size_t> (x * static_cast<int> (scope.size()) / scopeBox.getWidth())];
            peak = std::max (peak, std::abs (v));
            const float y = mid - juce::jlimit (-1.0f, 1.0f, v) * hh;
            x == 0 ? p.startNewSubPath (static_cast<float> (scopeBox.getX()), y) : p.lineTo (static_cast<float> (scopeBox.getX() + x), y);
        }
        const auto cm = js::get (js::get (S, "clip"), "mode").toString();
        g.setColour (peak > .95f && cm.isNotEmpty() && cm != "off" ? colours::coral : accent);
        g.strokePath (p, juce::PathStrokeType (1.4f));
    }
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    const auto& S = state.project();
    bool solo = false;
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            solo = solo || js::truthy (js::get (c, "solo"));
    auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
    const auto accent = lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
    const bool ascOnNow = js::truthy (js::get (js::get (S, "asc"), "on"));
    const auto ascT = ascOnNow ? model::ascTargets (S, model::ascOf (S)) : juce::Array<juce::var>();
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const auto r = stripBounds (static_cast<int> (i)).toFloat();
        if (! g.clipRegionIntersects (r.getSmallestIntegerContainer().expanded (2)))
            continue;
        const bool master = strips[i].id == "master";
        const auto obj = master ? S : model::chan (S, strips[i].id);
        const auto colour = master ? colours::ink : hex (js::get (obj, "color").toString());
        const bool off = ! master && (js::truthy (js::get (obj, "mute")) || (solo && ! js::truthy (js::get (obj, "solo"))));
        // the selected strip: the accent's tint and outline (a chosen option, as in Settings)
        const bool sel = strips[i].id == selected;
        g.setColour ((sel ? mix (accent, 10, colours::bg2) : colours::bg2).withAlpha (off ? .6f : 1.0f));
        g.fillRoundedRectangle (r, 9);
        g.setColour (sel ? accent.withAlpha (.7f) : static_cast<int> (i) == hoverStrip ? colours::line.brighter (.6f) : colours::line);
        g.drawRoundedRectangle (r.reduced (.5f), 9, sel ? 1.5f : 1.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withHeight (3).reduced (8, 0), 1.5f);
        g.setColour (colours::ink.withAlpha (off ? .5f : 1.0f));
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (master ? juce::String ("Master") : js::get (obj, "name").toString(), r.withHeight (26).withY (r.getY() + 6).reduced (6, 0), juce::Justification::centred, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::groteskBold, 12));
        bool autoT = false;
        for (auto& c : ascT)
            autoT = autoT || js::get (c, "id").toString() == strips[i].id;
        const auto num = master ? juce::String ("M") : juce::String (static_cast<int> (i)) + (js::truthy (js::get (js::get (mixHere (strips[i].id), "duck"), "src")) ? " SC" : autoT ? " auto" : "")
                                                  + (strip (strips[i].id) != strips[i].id ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 own")) : juce::String());
        g.drawText (num, r.withHeight (16).withY (r.getY() + 26), juce::Justification::centred, false);
        // the meters beside the fader: left and right
        const auto m = juce::Rectangle<float> (r.getCentreX() - 20, r.getY() + 84, 10, r.getHeight() - 124 - slotsH);
        g.setColour (colours::bg0);
        g.fillRoundedRectangle (m, 3);
        if (! master)
        {
            // mute and solo lights
            g.setColour (js::truthy (js::get (obj, "mute")) ? juce::Colour (0xff2a2f38) : accent);
            g.fillEllipse (ledBounds (static_cast<int> (i), false).toFloat());
            g.setColour (js::truthy (js::get (obj, "solo")) ? colours::sun : juce::Colour (0xff2a2f38));
            g.fillEllipse (ledBounds (static_cast<int> (i), true).toFloat());
        }
        else
        {
            const auto mode = js::get (js::get (S, "clip"), "mode").toString();
            g.setColour (colours::dim);
            g.setFont (font (Face::interMedium, 12));
            g.drawText (mode.isEmpty() || mode == "off" ? juce::String ("Out") : "Clip " + mode, r.withTop (r.getBottom() - slotsH - 28).withHeight (20), juce::Justification::centred, false);
        }
    }
    for (size_t i = 0; i < strips.size(); ++i)
    {
        // its plug-ins, at the foot of the strip: what is on a strip changes that sound
        const int si = static_cast<int> (i);
        if (! g.clipRegionIntersects (stripBounds (si).expanded (2)))
            continue;
        const auto list = model::effectList (S, strip (strips[i].id));
        const int n = list.isArray() ? list.size() : 0;
        g.setColour (colours::line);
        g.fillRect (stripBounds (si).getX() + 8, slotBounds (si, 0).getY() - 5, stripW - 16, 1);
        g.setFont (font (Face::interMedium, 11.5f));
        for (int k = 0; k < std::min (n, 3); ++k)
        {
            const auto b = slotBounds (si, k).toFloat();
            const bool more = k == 2 && n > 3, off = ! more && js::truthy (js::get (list[k], "bypass")), hover = overSlot == std::pair<int, int> (si, k);
            const bool isLit = ! more && litUid.isNotEmpty() && model::effectSlot (S, litUid).isObject()
                               && [&] { for (auto& p : model::effectPlaces (S, litUid)) if (p.uid == js::get (list[k], "uid").toString()) return true; return false; }();
            g.setColour (isLit ? accent.withAlpha (.55f) : mix (accent, off ? 5.0f : hover ? 34.0f : 22.0f, colours::bg0));
            g.fillRoundedRectangle (b, 4);
            g.setColour (colours::ink.withAlpha (off ? .45f : 1.0f));
            g.drawText (more ? "+" + juce::String (n - 2) + " more" : js::get (list[k], "name").toString(), b.reduced (5, 0), juce::Justification::centredLeft, true);
            if (off)
                g.fillRect (b.getX() + 5, b.getCentreY(), std::min (b.getWidth() - 10, 40.0f), 1.0f);
        }
        const auto b = slotBounds (si, std::min (n, 3)).toFloat();
        const bool hover = overSlot == std::pair<int, int> (si, std::min (n, 3));
        g.setColour (hover ? accent : colours::line.brighter (.25f));
        g.drawRoundedRectangle (b.reduced (.5f), 4, 1);
        g.setColour (hover ? colours::ink : colours::dim);
        g.drawText ("+ Plug-in", b, juce::Justification::centred, false);
    }
    if (litUid.isNotEmpty()) // what the plug-in under the mouse affects stays bright, the rest steps back
        for (size_t i = 0; i < strips.size(); ++i)
        {
            const auto b = stripBounds (static_cast<int> (i)).toFloat();
            if (lit.contains (strips[i].id) || lit.contains ("master"))
            {
                g.setColour (accent);
                g.drawRoundedRectangle (b.reduced (1), 9, 2.4f);
            }
            else
            {
                g.setColour (colours::bg1.withAlpha (.62f));
                g.fillRoundedRectangle (b, 9);
            }
        }
    // the effects of the selected strip
    const bool master = selected == "master";
    const auto selObj = master ? S : model::chan (S, selected);
    drawCard (g, juce::Rectangle<int> (6, stripH + 18, getWidth() - 12, getHeight() - stripH - 24)); // its effects on a card
    g.setColour (master ? colours::ink : hex (js::get (selObj, "color").toString()));
    g.fillEllipse (16.0f, stripH + 24 + 11.0f, 10, 10);
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 14));
    int insert = 0;
    if (auto* chans = js::get (S, "channels").getArray())
        insert = chans->indexOf (selObj) + 1;
    g.drawText (master ? juce::String ("Master") : js::get (selObj, "name").toString() + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 insert ")) + juce::String (insert),
                32, stripH + 24 + 6, 300, 20, juce::Justification::centredLeft, false);
    g.setColour (colours::dim);
    g.setFont (font (Face::interMedium, 12));
    for (auto& f : fx)
        g.drawText (f.label, f.knob->getBounds().getCentreX() - 32, f.knob->getBottom() + 2, 64, 16, juce::Justification::centred, false);
    {
        // one line that says what everything on this card changes
        const auto name = master ? juce::String() : js::get (selObj, "name").toString();
        const auto pattern = js::get (model::curPat (S), "name").toString();
        const bool own = strip (selected) != selected;
        juce::StringArray others; // patterns with settings of their own
        if (! master && ! own)
            for (auto& s : model::mixStrips (S))
                if (s.id != selected && model::channelOfStrip (s.id) == selected)
                    others.add (js::get (model::pat (S, s.id.fromFirstOccurrenceOf ("@", false, false)), "name").toString());
        g.setColour (own ? accent : colours::dim);
        g.setFont (font (Face::interMedium, 13));
        g.drawText (master ? juce::String ("You are changing the whole song.")
                    : own  ? "You are changing " + name + ", only in " + pattern + "."
                           : "You are changing " + name + (others.isEmpty() ? juce::String (shareMix.isVisible() ? ", in every pattern." : ".") : ", except in " + others.joinIntoString (" and ") + "."),
                    32, stripH + 24 + 27, getWidth() - 400, 18, juce::Justification::centredLeft, true);
        const auto head = [&] (const juce::String& s, int x) { g.setColour (colours::ink); g.setFont (font (Face::interSemiBold, 13)); g.drawText (s, x, eqBox.getY() - 22, 290, 18, juce::Justification::centredLeft, true); };
        head (master ? juce::String ("Plug-ins on the whole song") : "Plug-ins on " + name, addBtn.getX());
        head ("Tone and level", eqBox.getX());
        if (plugs.getHeight() <= 1)
        {
            const auto box = plugView.getBounds().toFloat().reduced (.5f);
            juce::Path outline, dashed;
            outline.addRoundedRectangle (box, 8);
            const float dash[] { 5, 4 };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, outline, dash, 2);
            g.setColour (colours::line.brighter (.3f));
            g.fillPath (dashed);
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 13));
            g.drawFittedText (master ? juce::String ("No plug-ins yet. One you add here changes everything you hear.")
                                     : "No plug-ins yet. One you add here changes only " + name + (own ? ", only in " + pattern : juce::String()) + ".",
                              plugView.getBounds().reduced (24, 10), juce::Justification::centred, 4, 1.0f);
        }
    }
    // the side panel
    const int sx = sideArea.getX(), sy = sideArea.getY() + 26;
    const auto text = [&] (const juce::String& t, juce::Rectangle<int> r, bool strong = false)
    {
        g.setColour (strong ? colours::ink : colours::dim);
        g.setFont (font (strong ? Face::interSemiBold : Face::interRegular, strong ? 13.0f : 12.0f));
        g.drawFittedText (t, r, juce::Justification::topLeft, 4, 1.0f);
    };
    if (! master)
    {
        text ("Sidechain", { sx, sy + 2, 90, 20 }, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interMedium, 12));
        g.drawText ("Amount", damt->getBounds().getCentreX() - 32, damt->getBottom() + 2, 64, 16, juce::Justification::centred, false);
        g.drawText ("Release", drel->getBounds().getCentreX() - 32, drel->getBottom() + 2, 64, 16, juce::Justification::centred, false);
        text ("Dips this channel every time the source plays, for that pumping sidechain feel.", { sx, sy + 92, sideArea.getWidth(), 34 });
        if (ascOnNow)
        {
            const auto a = model::ascOf (S);
            bool trigger = false;
            for (auto& c : model::ascSources (S, a))
                trigger = trigger || js::get (c, "id").toString() == selected;
            const int d = juce::roundToInt (model::ascDepth (a, selObj) * 100);
            text (trigger ? juce::String ("This channel triggers the automatic sidechain.")
                  : js::truthy (js::get (js::get (mixHere (selected), "duck"), "src")) ? juce::String ("Its own sidechain replaces the automatic one.")
                  : model::ascIn (a, selObj) ? "Ducks with the automatic sidechain" + (d < 100 ? " at " + juce::String (d) + "% depth." : juce::String ("."))
                                             : juce::String ("Left out of the automatic sidechain."),
                  { sx, sy + 128, sideArea.getWidth(), 20 });
        }
        if (js::get (selObj, "type").toString() == "vocal")
            text ("Auto-tune, the voice changer and presets are in the vocal studio.", { sx + 186, sy + 184, sideArea.getWidth() - 186, 34 });
    }
    else
    {
        text ("Clipper", { sx, sy + 2, 90, 20 }, true);
        // the master waveform; red when the clipper is cutting peaks
        g.setColour (colours::bg0);
        g.fillRoundedRectangle (scopeBox.toFloat(), 4);
        const int ay = sy + 100;
        text ("Automatic sidechain", { sx, ay + 2, 150, 20 }, true);
        g.setColour (colours::bg0);
        g.fillRoundedRectangle (curveBox.toFloat(), 4);
        const auto a = model::ascOf (S);
        const auto pts = model::curvePoints (js::get (a, "curve"));
        const double amt = js::toNumber (a, "amt");
        juce::Path line;
        for (int i = 0; i <= 60; ++i)
        {
            const double x = i / 60.0, c = pts.size() >= 2 ? model::ascCurve (pts, x) : 1.0;
            const float px = curveBox.getX() + static_cast<float> (x) * curveBox.getWidth(), py = curveBox.getY() + (4 + static_cast<float> (amt * (1 - c)) * 32) * curveBox.getHeight() / 40.0f;
            i == 0 ? line.startNewSubPath (px, py) : line.lineTo (px, py);
        }
        g.setColour (accent.withAlpha (ascOnNow ? 1.0f : .4f));
        g.strokePath (line, juce::PathStrokeType (1.5f));
        g.setColour (colours::dim);
        g.setFont (font (Face::interMedium, 12));
        g.drawText ("Depth", ascDepth->getBounds().getCentreX() - 32, ascDepth->getBottom() + 2, 64, 16, juce::Justification::centred, false);
        text (ascOnNow ? model::ascSummary (S) + "."
                       : juce::String ("Bass, synths, pads and vocals duck under the kick so it punches through. Drums are left alone unless you add them."),
              { sx, ay + 120, sideArea.getWidth(), 34 });
    }
}

void MixerView::paintSpectrum (juce::Graphics& g, juce::Rectangle<float> box)
{
    // rack.js drawSpec: the strip's live spectrum (30 Hz to 16 kHz), and a channel's EQ curve on top
    g.setColour (colours::bg0);
    g.fillRoundedRectangle (box, 6);
    const bool master = selected == "master";
    const auto obj = master ? state.project() : model::chan (state.project(), selected);
    const auto col = master ? juce::Colour (0xffdfe3ea) : hex (js::get (obj, "color").toString());
    const float W = box.getWidth(), H = box.getHeight();
    if (! sm.empty())
    {
        juce::Path p;
        p.startNewSubPath (box.getX(), box.getBottom());
        const double ny = 24000.0; // the tap runs at the mix rate; bins cover up to its Nyquist
        for (int x = 0; x <= static_cast<int> (W); x += 2)
        {
            const double f = 30 * std::pow (16000.0 / 30, x / W);
            const auto i = static_cast<size_t> (std::min (static_cast<double> (sm.size() - 1), std::round (f / ny * sm.size())));
            const float y = H - juce::jlimit (0.0f, 1.0f, (sm[i] + 95) / 85) * H;
            p.lineTo (box.getX() + x, box.getY() + y);
        }
        p.lineTo (box.getRight(), box.getBottom());
        p.closeSubPath();
        g.setColour (col.withAlpha (.2f));
        g.fillPath (p);
        g.setColour (col.withAlpha (.55f));
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }
    if (! master)
    {
        // rack.js eqResp: shelves at 180 Hz and 5.2 kHz, a bell at 1.1 kHz
        const auto eq = js::get (mixHere (selected), "eq");
        const double g0 = js::toNumber (eq[0]), g1 = js::toNumber (eq[1]), g2 = js::toNumber (eq[2]);
        juce::Path c;
        for (int x = 0; x <= 240; x += 4)
        {
            const double f = 30 * std::pow (16000.0 / 30, x / 240.0), oct = std::log2 (f / 1100);
            const double resp = g0 / (1 + std::pow (f / 180, 2)) + g1 * std::exp (-(oct * oct) / (2 * .75 * .75)) + g2 / (1 + std::pow (5200 / f, 2));
            const float px = box.getX() + static_cast<float> (x) / 240 * W, py = box.getY() + static_cast<float> (48 - resp * 3.2) / 96 * H;
            x == 0 ? c.startNewSubPath (px, py) : c.lineTo (px, py);
        }
        g.setColour (juce::Colour (0xff3a414e));
        const float mid = box.getCentreY();
        for (float x = box.getX(); x < box.getRight(); x += 7)
            g.fillRect (x, mid, 3.0f, 1.0f);
        g.setColour (col);
        g.strokePath (c, juce::PathStrokeType (2.0f));
    }
}

void MixerView::timerCallback()
{
    if (! isShowing() || (light && (++lightTick & 1) != 0))
        return;
    // the meters: a new peak shows at once, then falls
    for (size_t i = 0; i < strips.size(); ++i)
    {
        auto& s = strips[i];
        const auto v = meterOf ? meterOf (s.id) : std::pair<float, float> {};
        auto& d = shown[s.id];
        const auto next = std::pair<float, float> { std::max (v.first, d.first * .85f), std::max (v.second, d.second * .85f) };
        const auto shownAt = [] (float v) { return juce::roundToInt (juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (v, -60.0f) + 60) / 60) * 400); };
        const bool moved = shownAt (next.first) != shownAt (d.first) || shownAt (next.second) != shownAt (d.second);
        d = next;
        if (moved) // only this strip's meter is drawn again (not the strips' faders and knobs)
        {
            const auto r = stripBounds (static_cast<int> (i));
            layer->moved ({ r.getCentreX() - 21, r.getY() + 83, 12, r.getHeight() - 122 - slotsH });
        }
    }
    // the spectrum (2048-point FFT, Hann) and the master's scope
    if (readTap)
    {
        constexpr int N = 2048;
        std::vector<float> x (N);
        readTap (x.data(), N);
        // silence (nothing playing) and the display already settled: nothing to compute or draw
        float peak = 0;
        for (auto v : x)
            peak = std::max (peak, std::abs (v));
        if (peak < 1e-6f && quietTicks > 40)
            return;
        quietTicks = peak < 1e-6f ? quietTicks + 1 : 0;
        std::vector<double> re (N), im (N, 0.0);
        for (int i = 0; i < N; ++i)
            re[static_cast<size_t> (i)] = x[static_cast<size_t> (i)] * (.5 - .5 * std::cos (2 * juce::MathConstants<double>::pi * i / N));
        dsp::vdsp::fft (re, im, false);
        if (sm.size() != N / 2)
            sm.assign (N / 2, -100.0f);
        for (size_t i = 0; i < N / 2; ++i)
        {
            const double amp = std::sqrt (re[i] * re[i] + im[i] * im[i]) * 4 / N;
            const float db = static_cast<float> (20 * std::log10 (std::max (1e-9, amp)));
            sm[i] = std::max (db, sm[i] - 3.0f);
        }
        layer->moved (eqBox.expanded (2));
        if (selected == "master")
        {
            scope.assign (x.end() - 1024, x.end());
            layer->moved (scopeBox.expanded (2));
        }
    }
}

void MixerView::mouseDown (const juce::MouseEvent& e)
{
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const int idx = static_cast<int> (i);
        if (! stripBounds (idx).contains (e.getPosition()))
            continue;
        const auto id = strips[i].id;
        if (id != "master" && (ledBounds (idx, false).expanded (4).contains (e.getPosition()) || ledBounds (idx, true).expanded (4).contains (e.getPosition())))
        {
            const bool soloLed = ledBounds (idx, true).expanded (4).contains (e.getPosition());
            if (e.mods.isPopupMenu())
            {
                if (onLearn)
                    onLearn ("ch" + juce::String (idx) + (soloLed ? ".solo" : ".mute"));
                return;
            }
            state.commit();
            auto ch = model::chan (state.project(), id);
            js::set (ch, soloLed ? "solo" : "mute", ! js::truthy (js::get (ch, soloLed ? "solo" : "mute")));
            state.changed();
            return;
        }
        if (const auto [si, k] = slotAt (e.getPosition()); si == idx)
        {
            const auto its = strip (id);
            const auto list = model::effectList (state.project(), its);
            const int n = list.isArray() ? list.size() : 0;
            const auto at = onScreen (slotBounds (si, k));
            selected = id;
            rebuildFx();
            resized();
            repaint();
            if (k >= std::min (n, 3))
            {
                if (onAddEffect)
                    onAddEffect (its, at);
            }
            else if (! (k == 2 && n > 3)) // ("+2 more": they are listed below)
            {
                const auto uid = js::get (list[k], "uid").toString();
                if (e.mods.isPopupMenu() ? onEffectMenu != nullptr : onOpenEffect != nullptr)
                    e.mods.isPopupMenu() ? onEffectMenu (its, uid, at) : onOpenEffect (uid);
            }
            return;
        }
        selected = id; // picking a strip is not an undo step
        rebuildFx();
        resized();
        repaint();
        return;
    }
}
void MixerView::mouseExit (const juce::MouseEvent&)
{
    // (onto the strip's own fader or knob: still on the strip)
    if (hoverStrip >= 0 && stripBounds (hoverStrip).contains (getMouseXYRelative()))
        return;
    if (hoverStrip >= 0)
        repaint (stripBounds (hoverStrip).expanded (2));
    hoverStrip = -1;
    overSlot = { -1, -1 };
    lightUp ({});
}

void MixerView::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    int over = -1;
    for (size_t i = 0; i < strips.size(); ++i)
        if (stripBounds (static_cast<int> (i)).contains (p))
            over = static_cast<int> (i);
    if (over != hoverStrip)
    {
        if (hoverStrip >= 0)
            repaint (stripBounds (hoverStrip).expanded (2));
        hoverStrip = over;
        if (hoverStrip >= 0)
            repaint (stripBounds (hoverStrip).expanded (2));
    }
    if (const auto now = slotAt (p); now != overSlot)
    {
        overSlot = now;
        juce::String uid;
        if (now.first >= 0)
            if (const auto list = model::effectList (state.project(), strip (strips[static_cast<size_t> (now.first)].id)); list.isArray() && now.second < std::min (3, list.size()) && ! (now.second == 2 && list.size() > 3))
                uid = js::get (list[now.second], "uid").toString();
        lightUp (uid);
        repaint (0, 0, getWidth(), stripH + 12);
    }
    if (! onHint)
        return;
    if (overSlot.first >= 0)
    {
        const auto who = strips[static_cast<size_t> (overSlot.first)].id;
        onHint (litUid.isNotEmpty() ? js::get (model::effectSlot (state.project(), litUid), "name").toString() + " affects " + model::affectsText (state.project(), litUid) + ". Click to open it, right-click for more."
                                    : "Add a plug-in that affects " + (who == "master" ? juce::String ("the whole song") : "only " + js::get (model::chan (state.project(), who), "name").toString()));
        return;
    }
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const int idx = static_cast<int> (i);
        if (! stripBounds (idx).contains (p))
            continue;
        const bool master = strips[i].id == "master";
        if (! master && ledBounds (idx, false).expanded (4).contains (p))
            onHint ("On or off (mute). Right-click to control it from a MIDI controller.");
        else if (! master && ledBounds (idx, true).expanded (4).contains (p))
            onHint ("Solo: hear only soloed channels. Right-click to control it from a MIDI controller.");
        else
            onHint (master ? juce::String ("The master: everything you hear. Click to see its width and clipper below.")
                           : "Mixer insert " + juce::String (idx) + ". Click to see its EQ and effects below; drag the fader for its volume, the knob for its pan.");
        return;
    }
    if (eqBox.contains (p))
        onHint ("Live spectrum of this insert, with the EQ curve on top");
    else if (scopeBox.contains (p))
        onHint ("Master waveform. Red means the clipper is cutting peaks.");
    else
        onHint ({});
}

juce::Rectangle<int> MixerView::slotBounds (int i, int k) const
{
    const auto r = stripBounds (i);
    return { r.getX() + 5, r.getBottom() - slotsH + 6 + k * slotH, stripW - 10, slotH - 3 };
}

std::pair<int, int> MixerView::slotAt (juce::Point<int> p) const
{
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const int si = static_cast<int> (i);
        if (! stripBounds (si).contains (p))
            continue;
        const auto list = model::effectList (state.project(), strip (strips[i].id));
        for (int k = 0; k <= std::min (list.isArray() ? list.size() : 0, 3); ++k)
            if (slotBounds (si, k).contains (p))
                return { si, k };
    }
    return { -1, -1 };
}

void MixerView::lightUp (const juce::String& uid)
{
    if (uid == litUid)
        return;
    litUid = uid;
    lit.clear();
    for (auto& p : model::effectPlaces (state.project(), uid))
        lit.addIfNotAlreadyThere (model::channelOfStrip (p.strip));
    repaint (0, 0, getWidth(), stripH + 12);
}

juce::Rectangle<int> MixerView::PlugList::scope (int i) const { return row (i).withTrimmedLeft (34).withTrimmedRight (30).withTop (row (i).getY() + 21).withHeight (18); }

void MixerView::PlugList::paint (juce::Graphics& g)
{
    const auto& S = view.state.project();
    const auto list = model::effectList (S, view.strip (view.selected));
    auto* lf = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel());
    const auto accent = lf != nullptr ? lf->accent() : juce::Colour (0xff5fd6bd);
    for (int i = 0; list.isArray() && i < list.size(); ++i)
    {
        const auto uid = js::get (list[i], "uid").toString();
        const bool off = js::truthy (js::get (list[i], "bypass")), here = ! view.effectHere || view.effectHere (uid), hover = over == i;
        const auto r = row (i).toFloat();
        g.setColour (hover ? juce::Colour (0xff343b47) : colours::bg2.brighter (.05f));
        g.fillRoundedRectangle (r, 7);
        g.setColour (hover ? accent.withAlpha (.7f) : colours::line);
        g.drawRoundedRectangle (r.reduced (.5f), 7, 1);
        // on or off
        const auto p = juce::Rectangle<float> (15, 15).withCentre (power (i).toFloat().getCentre());
        g.setColour (off ? colours::dim : accent);
        juce::Path arc;
        arc.addCentredArc (p.getCentreX(), p.getCentreY(), 6.5f, 6.5f, 0, .65f, juce::MathConstants<float>::twoPi - .65f, true);
        arc.startNewSubPath (p.getCentreX(), p.getY() - .5f);
        arc.lineTo (p.getCentreX(), p.getCentreY());
        g.strokePath (arc, juce::PathStrokeType (hover && part == 1 ? 2.6f : 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::ink.withAlpha (off ? .5f : 1.0f));
        g.setFont (font (Face::interSemiBold, 14));
        g.drawText (js::get (list[i], "name").toString() + (! here ? " (not on this computer)" : off ? " (off)" : ""), row (i).withTrimmedLeft (34).withTrimmedRight (30).withHeight (23), juce::Justification::centredLeft, true);
        const auto s = scope (i).toFloat();
        g.setFont (font (Face::interMedium, 12));
        const auto text = "Affects " + model::affectsText (S, uid);
        const float w = std::min (s.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 22);
        g.setColour (hover && part == 2 ? accent.withAlpha (.38f) : accent.withAlpha (.16f));
        g.fillRoundedRectangle (s.withWidth (w).withX (s.getX() - 5), 5);
        g.setColour (hover && part == 2 ? colours::ink : accent);
        g.drawText (text, s.withWidth (w - 20), juce::Justification::centredLeft, true);
        juce::Path v;
        const float vx = s.getX() + w - 16, vy = s.getCentreY() - 1.5f;
        v.startNewSubPath (vx, vy);
        v.lineTo (vx + 3.5f, vy + 3.5f);
        v.lineTo (vx + 7, vy);
        g.strokePath (v, juce::PathStrokeType (1.6f));
        const auto x = juce::Rectangle<float> (9, 9).withCentre (remove (i).toFloat().getCentre());
        g.setColour (hover && part == 3 ? colours::coral : colours::dim);
        g.drawLine ({ x.getTopLeft(), x.getBottomRight() }, 1.7f);
        g.drawLine ({ x.getBottomLeft(), x.getTopRight() }, 1.7f);
    }
}

void MixerView::PlugList::mouseMove (const juce::MouseEvent& e)
{
    const auto list = model::effectList (view.state.project(), view.strip (view.selected));
    const int i = e.y / rowH, n = list.isArray() ? list.size() : 0, was = over, wasPart = part;
    over = i >= 0 && i < n ? i : -1;
    part = over < 0 ? 0 : power (i).contains (e.getPosition()) ? 1 : scope (i).contains (e.getPosition()) ? 2 : remove (i).contains (e.getPosition()) ? 3 : 0;
    if (over == was && part == wasPart)
        return;
    setMouseCursor (over >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setTooltip (over < 0 ? juce::String() : part == 1 ? juce::String ("On or off") : part == 2 ? juce::String ("Change what it affects") : part == 3 ? juce::String ("Take it off this sound") : juce::String ("Open it. Right-click for more"));
    view.lightUp (over >= 0 ? js::get (list[over], "uid").toString() : juce::String());
    repaint();
}

void MixerView::PlugList::mouseExit (const juce::MouseEvent&)
{
    over = -1;
    view.lightUp ({});
    repaint();
}

void MixerView::PlugList::mouseDown (const juce::MouseEvent& e)
{
    mouseMove (e);
    const auto its = view.strip (view.selected);
    const auto list = model::effectList (view.state.project(), its);
    if (over < 0 || ! list.isArray() || over >= list.size())
        return;
    const auto slot = list[over];
    const auto uid = js::get (slot, "uid").toString();
    const auto at = localAreaToGlobal (row (over));
    if (e.mods.isPopupMenu())
    {
        if (view.onEffectMenu)
            view.onEffectMenu (its, uid, at);
    }
    else if (part == 1)
    {
        view.state.commit();
        js::set (slot, "bypass", ! js::truthy (js::get (slot, "bypass")));
        view.state.changed();
    }
    else if (part == 2 && view.onEffectScope)
        view.onEffectScope (uid, localAreaToGlobal (scope (over)));
    else if (part == 3 && view.onRemoveEffect)
        view.onRemoveEffect (its, uid);
    else if (part == 0 && view.onOpenEffect)
        view.onOpenEffect (uid);
}
} // namespace bb::ui
