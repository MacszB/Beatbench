#include "ui/MixerView.h"

#include "model/JsValue.h"
#include "model/Project.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }
} // namespace

MixerView::MixerView (model::ProjectState& st) : state (st)
{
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
    refresh();
}

void MixerView::set (const juce::String& id, const juce::String& key, double value)
{
    state.beginGesture();
    if (id == "master")
        js::set (state.project(), key, value);
    else
        js::set (model::chan (state.project(), id), key, value);
    state.changed();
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
            s.fader->onValueChange = [this, id, f = s.fader.get()] { set (id, id == "master" ? "master" : "vol", f->getValue()); };
            addAndMakeVisible (*s.fader);
            if (id != "master")
            {
                s.pan = std::make_unique<Knob> (-1.0, 1.0, 0.0, "pan");
                s.pan->onValueChange = [this, id, k = s.pan.get()] { set (id, "pan", k->getValue()); };
                addAndMakeVisible (*s.pan);
            }
        }
        const auto obj = id == "master" ? state.project() : model::chan (state.project(), id);
        s.fader->setValue (js::toNumber (obj, id == "master" ? "master" : "vol"), juce::dontSendNotification);
        s.fader->setTooltip (id == "master" ? juce::String ("Master volume") : js::get (obj, "name").toString() + " volume");
        if (s.pan != nullptr)
        {
            s.pan->setValue (js::toNumber (obj, "pan"), juce::dontSendNotification);
            s.pan->setTooltip (js::get (obj, "name").toString() + " pan");
        }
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
    // the selected strip's effects (rack.js fx): rebuilt when the selection changes, else only updated
    const bool master = selected == "master";
    const auto obj = master ? state.project() : model::chan (state.project(), selected);
    if (fxFor != selected)
    {
        for (auto& f : fx)
            removeChildComponent (f.knob.get());
        fx.clear();
        fxFor = selected;
        struct Def { const char* key; const char* label; double min, max, def; };
        std::vector<Def> defs;
        if (master)
            defs = { { "mwid", "Width", 0, 2, 1 } };
        else
            defs = { { "eq0", "Low", -12, 12, 0 }, { "eq1", "Mid", -12, 12, 0 }, { "eq2", "High", -12, 12, 0 }, { "rev", "Reverb", 0, 1, 0 },
                     { "dly", "Delay", 0, 1, 0 },  { "drv", "Drive", 0, 1, 0 },   { "wid", "Width", 0, 1, 0 } };
        for (auto& d : defs)
        {
            FxKnob f { d.key, d.label, std::make_unique<Knob> (d.min, d.max, d.def, d.label) };
            const auto key = juce::String (d.key);
            f.knob->onValueChange = [this, key, k = f.knob.get()]
            {
                if (key.startsWith ("eq"))
                {
                    // eq is an array [low, mid, high] on the channel
                    state.beginGesture();
                    auto eq = js::get (model::chan (state.project(), selected), "eq");
                    if (auto* a = eq.getArray())
                        a->set (key.getLastCharacters (1).getIntValue(), k->getValue());
                    state.changed();
                }
                else
                    set (selected, key, k->getValue());
            };
            addAndMakeVisible (*f.knob);
            fx.push_back (std::move (f));
        }
    }
    for (auto& f : fx)
    {
        double v = f.key.startsWith ("eq") ? js::toNumber (js::get (obj, "eq")[f.key.getLastCharacters (1).getIntValue()])
                                           : js::isNullish (js::get (obj, f.key)) ? f.knob->getDoubleClickReturnValue() : js::toNumber (obj, f.key);
        f.knob->setValue (v, juce::dontSendNotification);
        f.knob->setTooltip ((master ? juce::String ("Master ") : js::get (obj, "name").toString() + " ") + f.label.toLowerCase());
    }
    clipMode.setVisible (master);
    const auto mode = js::get (js::get (state.project(), "clip"), "mode").toString();
    clipMode.setSelectedId (mode == "soft" ? 2 : mode == "hard" ? 3 : 1, juce::dontSendNotification);
}

juce::Rectangle<int> MixerView::ledBounds (int i, bool solo) const
{
    const auto r = stripBounds (i);
    return { r.getCentreX() + (solo ? 4 : -18), r.getBottom() - 26, 14, 14 };
}

void MixerView::resized()
{
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const auto r = stripBounds (static_cast<int> (i));
        if (strips[i].pan != nullptr)
            strips[i].pan->setBounds (r.getCentreX() - 14, r.getY() + 44, 28, 28);
        strips[i].fader->setBounds (r.getCentreX() - 2, r.getY() + 84, 32, r.getHeight() - 124);
    }
    auto fxArea = getLocalBounds().withTrimmedTop (stripH + 24).reduced (16, 8);
    fxArea.removeFromTop (24);
    for (auto& f : fx)
    {
        f.knob->setBounds (fxArea.removeFromLeft (64).removeFromTop (40).withSizeKeepingCentre (36, 36));
        fxArea.removeFromLeft (8);
    }
    clipMode.setBounds (fxArea.removeFromLeft (180).removeFromTop (30));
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
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const auto r = stripBounds (static_cast<int> (i)).toFloat();
        const bool master = strips[i].id == "master";
        const auto obj = master ? S : model::chan (S, strips[i].id);
        const auto colour = master ? colours::ink : hex (js::get (obj, "color").toString());
        const bool off = ! master && (js::truthy (js::get (obj, "mute")) || (solo && ! js::truthy (js::get (obj, "solo"))));
        g.setColour (colours::bg2.withAlpha (off ? .6f : 1.0f));
        g.fillRoundedRectangle (r, 8);
        g.setColour (strips[i].id == selected ? colour : colours::line);
        g.drawRoundedRectangle (r.reduced (.5f), 8, strips[i].id == selected ? 1.5f : 1.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withHeight (3).reduced (8, 0), 1.5f);
        g.setColour (colours::ink.withAlpha (off ? .5f : 1.0f));
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (master ? juce::String ("Master") : js::get (obj, "name").toString(), r.withHeight (26).withY (r.getY() + 6).reduced (6, 0), juce::Justification::centred, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::groteskBold, 12));
        g.drawText (master ? juce::String ("M") : juce::String (static_cast<int> (i)), r.withHeight (16).withY (r.getY() + 26), juce::Justification::centred, false);
        // the meter beside the fader (the master's level; channel meters come with per-strip metering)
        const auto m = juce::Rectangle<float> (r.getCentreX() - 18, r.getY() + 84, 8, r.getHeight() - 124);
        g.setColour (colours::bg0);
        g.fillRoundedRectangle (m, 3);
        if (master && masterLevel)
        {
            const float level = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (masterLevel(), -60.0f) + 60) / 60);
            juce::ColourGradient grad (juce::Colour (0xff4fcfb4), 0, m.getBottom(), colours::coral, 0, m.getY(), false);
            grad.addColour (.65, juce::Colour (0xff8fe0a0));
            grad.addColour (.82, colours::sun);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (m.withTop (m.getBottom() - m.getHeight() * level), 3);
        }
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
            g.drawText (mode.isEmpty() || mode == "off" ? juce::String ("Out") : "Clip " + mode, r.withTop (r.getBottom() - 30), juce::Justification::centred, false);
        }
    }
    // the effects of the selected strip
    const auto fxArea = getLocalBounds().withTrimmedTop (stripH + 24).reduced (16, 8);
    g.setColour (colours::line);
    g.drawHorizontalLine (stripH + 18, 0, static_cast<float> (getWidth()));
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 14));
    const auto selObj = selected == "master" ? S : model::chan (S, selected);
    g.drawText ((selected == "master" ? juce::String ("Master") : js::get (selObj, "name").toString()) + " effects", fxArea.withHeight (20), juce::Justification::left, false);
    g.setColour (colours::dim);
    g.setFont (font (Face::interMedium, 12));
    int x = fxArea.getX();
    for (auto& f : fx)
    {
        g.drawText (f.label, x, fxArea.getY() + 66, 64, 16, juce::Justification::centred, false);
        x += 72;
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
            state.commit();
            auto ch = model::chan (state.project(), id);
            js::set (ch, soloLed ? "solo" : "mute", ! js::truthy (js::get (ch, soloLed ? "solo" : "mute")));
            state.changed();
            return;
        }
        selected = id; // picking a strip is not an undo step
        rebuildFx();
        resized();
        repaint();
        return;
    }
}
} // namespace bb::ui
