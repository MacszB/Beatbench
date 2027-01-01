#include "ui/ChannelRack.h"
#include "model/PatternMix.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/SoundCatalog.h"
#include "model/Portamento.h"
#include "ui/SoundMenu.h"

namespace bb::ui
{
namespace
{
juce::Colour hex (const juce::String& s) { return juce::Colour::fromString ("ff" + s.trimCharactersAtStart ("#")); }

// rack.js: .row columns 14px led, 24px pan, 24px vol, 28px insert, 150px name, then steps; gap 7.
constexpr int padX = 12, gap = 7, ledW = 14, knobW = 24, insW = 28, nameW = 150;
constexpr int stepsX = padX + ledW + gap + knobW + gap + knobW + gap + insW + gap + nameW + gap;
// stepW: 24 px cells, 3 px apart, 4 px more between groups of four
int stepX (int s) { return stepsX + s * 27 + (s / 4) * 4; }
} // namespace

ChannelRack::ChannelRack (model::ProjectState& st) : state (st)
{
    layer = LayerCache::on (*this, [this] (juce::Graphics& g) { paintPlayStep (g); });
    prevPat.setTooltip ("Previous pattern");
    nextPat.setTooltip ("Next pattern");
    patName.setTooltip ("The pattern being edited");
    newPat.setTooltip ("New empty pattern");
    addChannel.setTooltip ("Add a channel: pick a sound by category");
    prevPat.onClick = [this] { changePattern (-1); };
    nextPat.onClick = [this] { changePattern (1); };
    newPat.onClick = [this] { newPattern(); };
    addChannel.onClick = [this] { addChannelMenu(); };
    clearBtn.setTooltip ("Delete every channel, with its steps and notes. Ctrl+Z brings them back");
    clearBtn.onClick = [this] { clearAll(); };
    for (auto* b : { &prevPat, &nextPat, &patName, &newPat, &addChannel, &clearBtn, &clonePat, &renamePat })
        addAndMakeVisible (b);
    clonePat.setTooltip ("Copy this pattern into a new one");
    for (auto* b : { &soundPrev, &soundName, &soundNext, &stepToolsBtn, &deleteBtn })
        addChildComponent (b);
    knobLayer.setInterceptsMouseClicks (false, true); // (clicks between the knobs reach the rows)
    addAndMakeVisible (knobLayer);
    const auto soundHint = juce::String ("The sound this channel plays. The arrows flip through similar sounds (hear them in the beat while it plays); click the name to hear and choose from every sound.");
    soundPrev.setTooltip (soundHint);
    soundNext.setTooltip (soundHint);
    soundName.setTooltip (soundHint);
    stepToolsBtn.setTooltip ("Shift, reverse, fill, humanize or accent this channel's steps");
    deleteBtn.setTooltip ("Delete this channel from the project");
    soundPrev.onClick = [this] { stepSound (-1); };
    soundNext.onClick = [this] { stepSound (1); };
    soundName.onClick = [this]
    {
        const auto id = js::get (state.project(), "sel").toString();
        // a sampler, vocal track, plug-in or audio track: where its sound is made (rack.js insp)
        const auto type = js::get (model::chan (state.project(), id), "type").toString();
        if (const auto& f = type == "sampler" ? onOpenSampler : type == "vocal" ? onOpenVocal : type == "vst3" ? onShowPlugin : type == "audio" ? onOpenMixer
                                                                                                                                  : std::function<void (const juce::String&)>();
            f != nullptr || type == "sampler" || type == "vocal" || type == "vst3" || type == "audio")
        {
            if (f)
                f (id);
            return;
        }
        pickSound (id);
    };
    stepToolsBtn.onClick = [this]
    {
        // the channel's menu has the step tools
        const auto id = js::get (state.project(), "sel").toString();
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].id == id)
                channelMenu (static_cast<int> (i));
    };
    deleteBtn.onClick = [this] { deleteChannel (js::get (state.project(), "sel").toString()); };
    patName.setTooltip ("The pattern being edited: click to pick another, right-click for rename, clone or delete");
    patName.addMouseListener (&patNameClick, false);
    patName.onClick = [this]
    {
        if (patNameClick.down)
        {
            patternMenu (js::get (state.project(), "cur").toString());
            return;
        }
        // pick a pattern (the web's select), and the pattern's actions under them
        juce::PopupMenu m;
        if (auto* pats = js::get (state.project(), "patterns").getArray())
            for (auto& p : *pats)
                m.addItem (js::get (p, "name").toString(), true, js::looseEquals (js::get (p, "id"), js::get (state.project(), "cur")), [this, id = js::get (p, "id")]
                {
                    js::set (state.project(), "cur", id);
                    state.changed();
                });
        m.addSeparator();
        m.addItem ("New pattern", [this] { newPattern(); });
        m.addItem ("This pattern...", [this] { patternMenu (js::get (state.project(), "cur").toString()); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patName));
    };
    renamePat.setTooltip ("Rename this pattern");
    clonePat.onClick = [this]
    {
        if (onSyncPlugins)
            onSyncPlugins();
        state.commit();
        auto copy = js::deepCopy (pattern());
        js::set (copy, "id", model::nid());
        js::set (copy, "name", js::get (copy, "name").toString() + " 2");
        js::get (state.project(), "patterns").getArray()->add (copy);
        js::set (state.project(), "cur", js::get (copy, "id"));
        state.changed();
    };
    renamePat.onClick = [this]
    {
        auto* w = new juce::AlertWindow ("Rename pattern", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", js::get (pattern(), "name").toString());
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim();
            if (r == 1 && name.isNotEmpty())
            {
                state.commit();
                js::set (model::curPat (state.project()), "name", name);
                state.changed();
            }
        }), true);
    };
    // pattern length (16 steps a bar), groove and the song's swing (rack.js #patLen, #patGroove)
    for (int bars : { 1, 2, 4, 8, 16 })
        lengthBox.addItem (juce::String (bars) + (bars == 1 ? " bar" : " bars"), bars * 16);
    lengthBox.setTooltip ("Length of this pattern");
    lengthBox.onChange = [this] { patternSettingsChanged(); };
    const std::pair<const char*, const char*> grooves[] = { { "none", "No groove" }, { "shuffle", "Shuffle (MPC)" }, { "triplet", "Triplet swing" },
                                                            { "laid", "Laid back" }, { "push", "Push (rushed)" }, { "drunk", "Drunk (loose, human)" } };
    int gid = 1;
    for (auto& [k, n] : grooves)
        grooveBox.addItem (n, gid++);
    grooveBox.setTooltip ("Groove: moves the steps of this pattern off the grid for feel");
    grooveBox.onChange = [this] { patternSettingsChanged(); };
    swingKnob = std::make_unique<Knob> (0.0, 1.0, 0.0, "Swing");
    swingKnob->setKey ("swing");
    swingKnob->setTooltip ("Swing: pushes every second step later");
    swingKnob->onValueChange = [this]
    {
        state.beginGesture();
        js::set (state.project(), "swing", swingKnob->getValue());
        state.changed();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &lengthBox, &grooveBox, swingKnob.get() })
        addAndMakeVisible (c);
    struct Def { const char* key; const char* label; double min, max, def, step; };
    for (const auto& d : { Def { "tone", "Tone", 0, 1, .6, 0 }, Def { "tune", "Tune", -24, 24, 0, 1 }, Def { "att", "Attack", 0, 1, 0, 0 },
                           Def { "rel", "Release", 0, 1, 1.0 / 3, 0 }, Def { "glide", "Glide", 0, 1, 0, 0 } })
    {
        InspKnob k { d.key, d.label, std::make_unique<Knob> (d.min, d.max, d.def, d.label) };
        k.knob->setKey (d.key);
        if (d.step > 0)
            k.knob->setRange (d.min, d.max, d.step);
        k.knob->onValueChange = [this, key = juce::String (d.key), kn = k.knob.get()]
        {
            auto ch = model::chan (state.project(), js::get (state.project(), "sel"));
            if (! js::truthy (ch))
                return;
            state.beginGesture();
            js::set (key == "tone" ? model::mixOf (state.project(), model::stripIn (state.project(), js::get (ch, "id").toString())) : ch, key, kn->getValue());
            state.soundChanged();
        };
        addAndMakeVisible (*k.knob);
        insp.push_back (std::move (k));
    }
    refresh();
}

juce::var ChannelRack::pattern() const { return model::curPat (state.project()); }

void ChannelRack::refresh()
{
    patName.setButtonText (js::get (pattern(), "name").toString());
    syncInspector();
    lengthBox.setSelectedId (static_cast<int> (js::toNumber (pattern(), "len")), juce::dontSendNotification);
    {
        static const juce::StringArray keys { "none", "shuffle", "triplet", "laid", "push", "drunk" };
        const auto g = js::get (js::get (pattern(), "groove"), "type").toString();
        grooveBox.setSelectedId (std::max (0, keys.indexOf (g)) + 1, juce::dontSendNotification);
    }
    swingKnob->setValue (js::toNumber (state.project(), "swing"), juce::dontSendNotification);
    {
        const auto ch = model::chan (state.project(), js::get (state.project(), "sel"));
        for (auto& k : insp)
        {
            const auto v = js::get (juce::String (k.key) == "tone" ? model::mixOf (state.project(), model::stripIn (state.project(), js::get (ch, "id").toString())) : ch, k.key);
            k.knob->setValue (js::isNullish (v) ? k.knob->getDoubleClickReturnValue() : static_cast<double> (v), juce::dontSendNotification);
            k.knob->setTooltip (js::get (ch, "name").toString() + " " + juce::String (k.label).toLowerCase()
                                + (juce::String (k.key) == "glide" ? ": one note at a time, each sliding into the next when they touch or overlap (the piano roll's Glide button has more)" : ""));
            k.knob->setEnabled (js::truthy (ch));
        }
    }
    rebuildRows();
    resized();
    repaint();
}

void ChannelRack::rebuildRows()
{
    const auto* channels = js::get (state.project(), "channels").getArray();
    const int n = channels != nullptr ? channels->size() : 0;
    // keep the knobs of existing rows (so a drag in progress survives a refresh)
    std::vector<Row> next;
    for (int i = 0; i < n; ++i)
    {
        const auto& c = channels->getReference (i);
        const auto id = js::get (c, "id").toString();
        auto it = std::find_if (rows.begin(), rows.end(), [&id] (const Row& r) { return r.id == id; });
        Row r;
        if (it != rows.end())
            r = std::move (*it);
        else
        {
            r.id = id;
            r.pan = std::make_unique<Knob> (-1.0, 1.0, 0.0, "Pan");
            r.vol = std::make_unique<Knob> (0.0, 1.0, 0.8, "Volume");
            r.pan->setKey ("pan");
            r.vol->setKey ("vol");
            for (auto* k : { r.pan.get(), r.vol.get() })
            {
                knobLayer.addAndMakeVisible (k);
                const bool isPan = k == r.pan.get();
                k->onValueChange = [this, id, isPan, k]
                {
                    // a knob drag is one undo step (B.c1 ... B.endGesture, ended by the main view)
                    state.beginGesture();
                    js::set (model::mixOf (state.project(), model::stripIn (state.project(), id)), isPan ? "pan" : "vol", k->getValue());
                    state.soundChanged (isPan ? juce::String() : id);
                };
            }
        }
        const auto name = js::get (c, "name").toString();
        r.pan->setTooltip (name + " pan");
        r.vol->setTooltip (name + " volume");
        const auto mix = model::mixOf (state.project(), model::stripIn (state.project(), id));
        r.pan->setValue (js::toNumber (mix, "pan"), juce::dontSendNotification);
        r.vol->setValue (js::toNumber (mix, "vol"), juce::dontSendNotification);
        next.push_back (std::move (r));
    }
    for (auto& old : rows) // removed channels' knobs go
        if (old.pan != nullptr)
        {
            knobLayer.removeChildComponent (old.pan.get());
            knobLayer.removeChildComponent (old.vol.get());
        }
    rows = std::move (next);
}

juce::Rectangle<int> ChannelRack::rowBounds (int i) const { return { 0, barHeight + 6 + i * rowHeight - scrollY, getWidth(), rowHeight }; }
std::vector<juce::Rectangle<int>> ChannelRack::spotsFor (const juce::String& id, bool reveal)
{
    const auto of = [] (const juce::Component& c) { return c.isVisible() && ! c.getBounds().isEmpty() ? std::vector<juce::Rectangle<int>> { c.getBounds() } : std::vector<juce::Rectangle<int>>(); };
    if (id == "rack-pattern")
        return { patName.getBounds() };
    if (id == "rack-new")
        return of (newPat.isVisible() ? newPat : patName);
    if (id == "rack-clone")
        return of (clonePat.isVisible() ? clonePat : patName);
    if (id == "rack-length")
        return of (lengthBox);
    if (id == "rack-groove")
        return of (grooveBox);
    if (id == "rack-swing")
        return of (*swingKnob);
    if (id == "rack-add")
        return of (addChannel);
    if (id == "rack-clear")
        return of (clearBtn);
    if (id == "rack-inspector")
        return { getLocalBounds().removeFromBottom (inspHeight) };
    const auto kind = id.upToFirstOccurrenceOf (":", false, false), rest = id.fromFirstOccurrenceOf (":", false, false);
    if (kind != "rack-name" && kind != "rack-row" && kind != "rack-cells")
        return {};
    const auto channel = rest.upToFirstOccurrenceOf (":", false, false);
    const auto shown = getLocalBounds().withTrimmedTop (barHeight).withTrimmedBottom (inspHeight);
    for (int i = 0; i < static_cast<int> (rows.size()); ++i)
        if (rows[static_cast<size_t> (i)].id == channel)
        {
            if (reveal && rowBounds (i).getY() < shown.getY())
                scrollRows (rowBounds (i).getY() - shown.getY() - 6);
            else if (reveal && rowBounds (i).getBottom() > shown.getBottom())
                scrollRows (rowBounds (i).getBottom() - shown.getBottom() + 6);
            std::vector<juce::Rectangle<int>> out;
            const int len = static_cast<int> (js::toNumber (pattern(), "len"));
            if (kind == "rack-name")
                out.push_back (nameBounds (i));
            else if (kind == "rack-row")
                out.push_back (stepBounds (i, 0).getUnion (stepBounds (i, std::max (1, len) - 1)));
            else
                for (auto& s : juce::StringArray::fromTokens (rest.fromFirstOccurrenceOf (":", false, false), ",", {}))
                    if (const int k = s.getIntValue(); k < len)
                        out.push_back (stepBounds (i, k));
            for (auto& r : out)
                r = r.getIntersection (shown);
            out.erase (std::remove_if (out.begin(), out.end(), [] (auto& r) { return r.isEmpty(); }), out.end());
            if (out.empty()) // (steps past the edge of a narrow window)
                out.push_back (nameBounds (i).getIntersection (shown));
            return out;
        }
    return {};
}

juce::Rectangle<int> ChannelRack::ledBounds (int i) const { return rowBounds (i).withX (padX).withWidth (ledW).withSizeKeepingCentre (ledW, ledW); }
namespace
{
// the mixer insert's number box of a row (rack.js .ins)
juce::Rectangle<int> insBoundsOf (juce::Rectangle<int> row) { return row.withX (padX + ledW + gap + 2 * (knobW + gap)).withWidth (insW).withSizeKeepingCentre (insW, 24); }
} // namespace

juce::Rectangle<int> ChannelRack::nameBounds (int i) const
{
    return rowBounds (i).withX (padX + ledW + gap + knobW + gap + knobW + gap + insW + gap).withWidth (nameW).withSizeKeepingCentre (nameW, 30);
}
juce::Rectangle<int> ChannelRack::stepBounds (int r, int s) const { return rowBounds (r).withX (stepX (s)).withWidth (24).withSizeKeepingCentre (24, 30); }

void ChannelRack::resized()
{
    auto bar = getLocalBounds().removeFromTop (barHeight).reduced (10, 7);
    // + Add channel keeps its width; when the window is narrow the pattern's name gives way first, then
    // the groove box, and the groove and swing hide only when even a small groove box can't fit
    addChannel.setBounds (bar.removeFromRight (124));
    bar.removeFromRight (8);
    // Clear all, where everything else still fits (a channel's right-click menu has it too)
    const bool showClear = bar.getWidth() >= 440 + 82;
    clearBtn.setVisible (showClear);
    if (showClear)
    {
        clearBtn.setBounds (bar.removeFromRight (74));
        bar.removeFromRight (8);
    }
    // (narrower still: Clone and Rename, then New, leave; the pattern's own menu has them. The length stays)
    const bool showNew = bar.getWidth() >= 302, showMore = bar.getWidth() >= 440;
    newPat.setVisible (showNew);
    clonePat.setVisible (showMore);
    renamePat.setVisible (showMore);
    const int fixedW = 30 + 4 + 4 + 30 + 10 + 90 + (showNew ? 8 + 56 : 0) + (showMore ? 4 + 60 + 4 + 70 : 0); // without the name and the groove
    const int spare = bar.getWidth() - fixedW;
    const int patW = juce::jlimit (60, 150, spare - (8 + 170 + 8 + 28));
    const int grooveW = std::min (170, spare - patW - (8 + 8 + 28));
    prevPat.setBounds (bar.removeFromLeft (30));
    bar.removeFromLeft (4);
    patName.setBounds (bar.removeFromLeft (patW));
    bar.removeFromLeft (4);
    nextPat.setBounds (bar.removeFromLeft (30));
    if (showNew)
    {
        bar.removeFromLeft (8);
        newPat.setBounds (bar.removeFromLeft (56));
    }
    if (showMore)
    {
        bar.removeFromLeft (4);
        clonePat.setBounds (bar.removeFromLeft (60));
        bar.removeFromLeft (4);
        renamePat.setBounds (bar.removeFromLeft (70));
    }
    bar.removeFromLeft (10);
    lengthBox.setBounds (bar.removeFromLeft (90));
    bar.removeFromLeft (8);
    const bool grooveFits = grooveW >= 100;
    grooveBox.setVisible (grooveFits);
    swingKnob->setVisible (grooveFits);
    if (grooveFits)
    {
        grooveBox.setBounds (bar.removeFromLeft (grooveW));
        bar.removeFromLeft (8);
        swingKnob->setBounds (bar.removeFromLeft (28));
    }
    auto bottom = getLocalBounds().removeFromBottom (inspHeight).reduced (12, 6);
    bottom.removeFromLeft (150); // the selected channel's name is drawn there
    {
        auto sp = bottom.removeFromLeft (172).withSizeKeepingCentre (172, 26);
        soundPrev.setBounds (sp.removeFromLeft (26));
        soundNext.setBounds (sp.removeFromRight (26));
        soundName.setBounds (sp.reduced (3, 0));
        bottom.removeFromLeft (12);
    }
    const auto* selSnd = model::SoundCatalog::builtIn().find (js::get (model::chan (state.project(), js::get (state.project(), "sel")), "type").toString());
    const bool drum = selSnd != nullptr && selSnd->kind == "drum";
    const bool glides = model::canGlide (model::chan (state.project(), js::get (state.project(), "sel")));
    for (auto& k : insp)
    {
        if (drum && juce::String (k.key) == "att")
        {
            k.knob->setBounds ({}); // (a drum has no attack: no gap where it was)
            continue;
        }
        if (juce::String (k.key) == "glide" && ! glides)
        {
            k.knob->setBounds ({}); // (drums, vocals, audio tracks, plug-ins and chopped samples)
            continue;
        }
        auto cell = bottom.removeFromLeft (96);
        k.knob->setBounds (cell.removeFromLeft (32).withSizeKeepingCentre (28, 28));
        k.knob->setVisible (! rows.empty()); // (no channels: nothing for them to turn)
    }
    // Step tools and Delete when there is room for them (both are in the channel's menu too)
    for (auto* b : { &stepToolsBtn, &deleteBtn })
    {
        const int w = b == &stepToolsBtn ? 92 : 66;
        if (bottom.getWidth() >= w + 6)
        {
            bottom.removeFromLeft (6);
            b->setBounds (bottom.removeFromLeft (w).withSizeKeepingCentre (w, 26));
        }
        else
            b->setBounds ({});
    }
    syncInspector();
    knobLayer.setBounds (0, barHeight, getWidth(), std::max (0, getHeight() - barHeight - inspHeight));
    placeRowKnobs();
}

void ChannelRack::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    g.setColour (colours::line);
    g.drawHorizontalLine (barHeight, 0, static_cast<float> (getWidth()));
    const auto* channels = js::get (state.project(), "channels").getArray();
    if (channels == nullptr || channels->isEmpty())
    {
        drawEmptyHint (g, getLocalBounds().withTrimmedTop (barHeight).withTrimmedBottom (inspHeight),
                       "Drag a sound here from the browser, or press + Add channel");
        return;
    }
    const auto p = pattern();
    const int len = static_cast<int> (js::toNumber (p, "len"));
    bool solo = false;
    for (auto& c : *channels)
        solo = solo || js::truthy (js::get (c, "solo"));
    const auto accent = dynamic_cast<BeatbenchLookAndFeel*> (&getLookAndFeel()) != nullptr ? dynamic_cast<BeatbenchLookAndFeel&> (getLookAndFeel()).accent()
                                                                                         : juce::Colour (0xff5fd6bd);
    g.saveState();
    g.reduceClipRegion (getLocalBounds().withTrimmedTop (barHeight + 1));
    for (int i = 0; i < channels->size(); ++i)
    {
        if (! g.clipRegionIntersects (rowBounds (i).expanded (2)))
            continue;
        const auto& c = channels->getReference (i);
        const auto id = js::get (c, "id").toString();
        const auto colour = hex (js::get (c, "color").toString());
        const bool muted = js::truthy (js::get (c, "mute")), off = muted || (solo && ! js::truthy (js::get (c, "solo")));
        const bool selected = js::looseEquals (js::get (state.project(), "sel"), js::get (c, "id"));

        // .led
        const auto led = ledBounds (i).toFloat();
        g.setColour (muted ? juce::Colour (0xff2a2f38) : accent);
        g.fillEllipse (led);
        // .ins
        const auto ins = rowBounds (i).withX (padX + ledW + gap + 2 * (knobW + gap)).withWidth (insW).withSizeKeepingCentre (insW, 24).toFloat();
        g.setColour (juce::Colour (0xff1a1e25));
        g.fillRoundedRectangle (ins, 4);
        g.setColour (juce::Colour (0xff30363f));
        g.drawRoundedRectangle (ins, 4, 1);
        g.setColour (colours::dim);
        g.setFont (font (Face::groteskBold, 13));
        g.drawText (juce::String (i + 1), ins, juce::Justification::centred, false);
        // .cn: the name button with the channel's colour on its left
        const auto name = nameBounds (i).toFloat();
        const float alpha = off ? .45f : 1.0f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3b4250).withMultipliedAlpha (alpha), 0, name.getY(), juce::Colour (0xff333a46).withMultipliedAlpha (alpha), 0,
                                                 name.getBottom(), false));
        g.fillRoundedRectangle (name, 6);
        g.setColour (selected ? colour : juce::Colour (0xff454d5c));
        g.drawRoundedRectangle (name, 6, 1);
        if (picked.size() > 1 && picked.count (id) != 0)
        {
            g.setColour (accent.withAlpha (.85f));
            g.drawRoundedRectangle (name.expanded (1.5f), 7, 2);
        }
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (name.withWidth (4), 2);
        g.setColour (colours::ink.withMultipliedAlpha (alpha));
        g.setFont (font (Face::interMedium, 14));
        g.drawText (js::get (c, "name").toString(), name.toNearestInt().withTrimmedLeft (12).withTrimmedRight (6), juce::Justification::centredLeft, true);

        if (js::get (c, "type").toString() == "audio")
        {
            // an audio track: its arm button and what it records, where the steps would be
            const auto lane = laneBounds (i).toFloat();
            g.setColour (juce::Colour (0xff1a1e25));
            g.fillRoundedRectangle (lane, 5);
            const bool armed = js::truthy (js::get (c, "arm"));
            const auto arm = armBounds (i).toFloat();
            g.setColour (armed ? juce::Colour (0xffe5484d) : juce::Colour (0xff3b424f));
            g.fillEllipse (arm);
            g.setColour (armed ? juce::Colours::white.withAlpha (.9f) : juce::Colour (0xff8b93a3));
            g.drawEllipse (arm.reduced (.5f), 1.2f);
            const auto in = js::get (c, "input").toString();
            g.setColour (colours::ink.withMultipliedAlpha (alpha));
            g.setFont (font (Face::interMedium, 13));
            g.drawText ((armed ? juce::String ("Armed: Record records ") : juce::String ("Records ")) + (in == "stereo" ? "Inputs 1 + 2 (stereo)" : "Input " + (in.isEmpty() ? juce::String ("1") : in))
                            + (armed ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "you hear it through this track" : juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "click the circle to arm"),
                        lane.toNearestInt().withTrimmedLeft (lane.getHeight() > 0 ? static_cast<int> (lane.getHeight()) + 4 : 0).withTrimmedRight (8), juce::Justification::centredLeft, true);
            continue;
        }
        // the step cells (.st i): darker every other group of four, lit in the channel colour
        const auto data = js::get (js::get (p, "data"), id);
        const auto* steps = js::get (data, "steps").getArray();
        const auto* notes = js::get (data, "notes").getArray();
        if (notes != nullptr && notes->size() > 0)
        {
            const auto box = rowBounds (i).withX (stepX (0)).withRight (stepX (len - 1) + 24).withSizeKeepingCentre (stepX (len - 1) + 24 - stepX (0), 30);
            g.setColour (juce::Colour (0xff1a1e25));
            g.fillRoundedRectangle (box.toFloat(), 5);
            g.setColour (colour.withMultipliedAlpha (alpha));
            for (auto& note : *notes)
            {
                const double s = js::toNumber (note, "s"), l = js::toNumber (note, "l"), pitch = js::toNumber (note, "p");
                const float x = static_cast<float> (box.getX() + s / len * box.getWidth());
                const float w = std::max (2.0f, static_cast<float> (l / len * box.getWidth()));
                const float y = static_cast<float> (box.getBottom() - 4 - std::fmod (pitch - 36, 48) / 48 * (box.getHeight() - 8));
                g.fillRect (x, y - 1.5f, w, 3.0f);
            }
            continue;
        }
        for (int s = 0; s < len; ++s)
        {
            const auto cell = stepBounds (i, s).toFloat();
            const double v = steps != nullptr && s < steps->size() ? js::toNumber (steps->getReference (s)) : 0;
            if (v > 0)
            {
                const float o = static_cast<float> (v < .99 ? .3 + .7 * v : 1.0) * alpha;
                g.setGradientFill (juce::ColourGradient (mix (colour, 85, juce::Colours::white).withMultipliedAlpha (o), 0, cell.getY(), colour.withMultipliedAlpha (o), 0,
                                                         cell.getBottom(), false));
            }
            else
            {
                // unlit: a flat fill (the old top-to-bottom gradient was a few shades and cost the most time to draw)
                const bool group = (s >> 2) % 2 != 0;
                g.setColour ((group ? juce::Colour (0xff424958) : juce::Colour (0xff373e4a)).withMultipliedAlpha (alpha));
            }
            g.fillRoundedRectangle (cell, 5);
            if (i == hoverRow && s == hoverStep)
            {
                g.setColour (juce::Colours::white.withAlpha (v > 0 ? .22f : .10f));
                g.fillRoundedRectangle (cell, 5);
                g.setColour (juce::Colours::white.withAlpha (.35f));
                g.drawRoundedRectangle (cell.reduced (.5f), 5, 1);
            }
        }
        if (selected) // .sdot
        {
            g.setColour (colour);
            g.fillEllipse (static_cast<float> (stepX (len - 1) + 24 + 8), static_cast<float> (rowBounds (i).getCentreY() - 3), 6, 6);
        }
    }
    g.restoreState();

    // the inspector bar: the selected channel and its knobs' labels
    const auto bottom = getLocalBounds().removeFromBottom (inspHeight);
    g.setColour (colours::bg2);
    g.fillRect (bottom);
    g.setColour (colours::line);
    g.drawHorizontalLine (bottom.getY(), 0, static_cast<float> (getWidth()));
    const auto sel = model::chan (state.project(), js::get (state.project(), "sel"));
    g.setColour (js::truthy (sel) ? hex (js::get (sel, "color").toString()) : colours::dim);
    g.fillEllipse (14, static_cast<float> (bottom.getCentreY() - 5), 10, 10);
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 14));
    g.drawText (js::truthy (sel) ? js::get (sel, "name").toString() : juce::String ("No channel"), 32, bottom.getY(), 126, bottom.getHeight(), juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interMedium, 12));
    for (auto& k : insp) // beside each knob
        if (k.knob->isVisible() && ! k.knob->getBounds().isEmpty())
            g.drawText (k.label, k.knob->getRight() + 6, bottom.getY(), 60, bottom.getHeight(), juce::Justification::centredLeft, false);
}

int ChannelRack::hitRow (juce::Point<int> p) const
{
    for (int i = 0; i < static_cast<int> (rows.size()); ++i)
        if (rowBounds (i).contains (p) && p.y > barHeight)
            return i;
    return -1;
}

bool ChannelRack::isAudio (int row) const
{
    return row >= 0 && row < static_cast<int> (rows.size()) && js::get (model::chan (state.project(), rows[static_cast<size_t> (row)].id), "type").toString() == "audio";
}

juce::Rectangle<int> ChannelRack::laneBounds (int row) const
{
    const int len = static_cast<int> (js::toNumber (pattern(), "len"));
    return rowBounds (row).withX (stepX (0)).withRight (stepX (std::max (1, len) - 1) + 24).withSizeKeepingCentre (stepX (std::max (1, len) - 1) + 24 - stepX (0), 30);
}

void ChannelRack::inputMenu (int row)
{
    const auto id = rows[static_cast<size_t> (row)].id;
    const auto cur = js::get (model::chan (state.project(), id), "input").toString();
    juce::PopupMenu m;
    m.addSectionHeader ("Record from");
    for (auto [v, l] : { std::pair<const char*, const char*> { "1", "Input 1 (mono)" }, { "2", "Input 2 (mono)" }, { "stereo", "Inputs 1 + 2 (stereo)" } })
        m.addItem (l, true, cur == v || (cur.isEmpty() && juce::String (v) == "1"), [this, id, v = juce::String (v)]
        {
            state.commit();
            js::set (model::chan (state.project(), id), "input", v);
            state.changed();
            repaint();
            if (onArmChanged)
                onArmChanged();
        });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

std::pair<int, int> ChannelRack::hitStep (juce::Point<int> p) const
{
    const int r = hitRow (p);
    if (r < 0)
        return { -1, -1 };
    if (isAudio (r))
        return { r, -1 }; // an audio track has no steps
    const int len = static_cast<int> (js::toNumber (pattern(), "len"));
    for (int s = 0; s < len; ++s)
        if (stepBounds (r, s).expanded (1, 0).contains (p))
            return { r, s };
    return { r, -1 };
}

void ChannelRack::setStep (int r, int s, double value, bool inStroke)
{
    auto cellVar = model::cell (pattern(), rows[static_cast<size_t> (r)].id);
    auto* steps = js::get (cellVar, "steps").getArray();
    if (steps == nullptr || s >= steps->size())
        return;
    if ((js::toNumber (steps->getReference (s)) != 0) == (value != 0) && value != .5)
        return; // setStep: nothing to change
    steps->set (s, value);
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (inStroke)
    {
        repaint (stepBounds (r, s).expanded (2)); // just this step
        strokeDirty = true;
        tellStroke (false);
    }
    else
    {
        state.changed();
        repaint (rowBounds (r));
    }
    if (value > 0 && onAudition && (! inStroke || now - strokeHeardMs >= 90))
    {
        strokeHeardMs = now;
        onAudition (model::chan (state.project(), rows[static_cast<size_t> (r)].id));
    }
}

void ChannelRack::tellStroke (bool now)
{
    const double t = juce::Time::getMillisecondCounterHiRes();
    if (! strokeDirty || (! now && t - strokeToldMs < 50))
        return;
    strokeDirty = false;
    strokeToldMs = t;
    state.changed();
}

void ChannelRack::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        panFromY = e.getPosition().y;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        return;
    }
    const auto p = e.getPosition();
    const auto [r, s] = hitStep (p);
    {
        // a right-drag that starts anywhere empty in the rows (a gap, beside the steps, below the last row)
        // erases the steps it passes over; a right-click on a name, light, insert number or audio lane keeps
        // its own meaning
        const bool inRows = p.y > barHeight && p.y < getHeight() - inspHeight && ! rows.empty();
        const bool onSomething = r >= 0 && (nameBounds (r).contains (p) || ledBounds (r).expanded (4).contains (p) || insBoundsOf (rowBounds (r)).contains (p)
                                            || (isAudio (r) && laneBounds (r).contains (p)));
        if (e.mods.isPopupMenu() && s < 0 && inRows && ! onSomething)
        {
            state.commit();
            paintRow = std::max (0, r); // (an erase stroke crosses rows: any row will do)
            paintValue = 0;
            erasing = true;
            paintLast = p;
            strokeToldMs = strokeHeardMs = 0;
            return;
        }
    }
    if (r < 0)
        return;
    const auto id = rows[static_cast<size_t> (r)].id;
    auto ch = model::chan (state.project(), id);
    if (insBoundsOf (rowBounds (r)).contains (p) && ! e.mods.isPopupMenu())
    {
        // rack.js: the insert number opens the channel in the mixer
        if (onOpenMixer)
            onOpenMixer (id);
        return;
    }
    if (isAudio (r) && laneBounds (r).contains (p) && ! e.mods.isPopupMenu())
    {
        if (armBounds (r).expanded (3).contains (p))
        {
            // armed: Record records it (one track at a time, so arming one disarms the others)
            const bool arm = ! js::truthy (js::get (ch, "arm"));
            for (auto& c : *js::get (state.project(), "channels").getArray())
                if (js::get (c, "type").toString() == "audio")
                    js::set (c, "arm", false);
            js::set (ch, "arm", arm);
            js::set (state.project(), "sel", id);
            state.changed();
            repaint();
            if (onArmChanged)
                onArmChanged();
        }
        else
            inputMenu (r);
        return;
    }
    if (s >= 0)
    {
        const auto* steps = js::get (model::cell (pattern(), id), "steps").getArray();
        const double v0 = steps != nullptr && s < steps->size() ? js::toNumber (steps->getReference (s)) : 0;
        state.commit();
        if (e.mods.isShiftDown() && e.mods.isLeftButtonDown())
        {
            setStep (r, s, v0 > 0 && v0 <= .6 ? 1.0 : .5); // a soft hit, or back to full
            if (onHint)
                onHint ("Step velocity " + juce::String (juce::roundToInt ((v0 > 0 && v0 <= .6 ? 1.0 : .5) * 100)) + "%");
            return;
        }
        paintRow = r;
        paintValue = e.mods.isPopupMenu() ? 0 : (v0 != 0 ? 0 : 1);
        erasing = e.mods.isPopupMenu();
        paintLast = p;
        strokeToldMs = strokeHeardMs = 0; // (the first step is told and heard at once)
        setStep (r, s, paintValue, true);
        return;
    }
    if (ledBounds (r).expanded (4).contains (p))
    {
        state.commit();
        if (e.mods.isPopupMenu()) // right-click solos
        {
            const bool solo = ! js::truthy (js::get (ch, "solo"));
            for (auto& c : *js::get (state.project(), "channels").getArray())
                js::set (c, "solo", false);
            js::set (ch, "solo", solo);
        }
        else
            js::set (ch, "mute", ! js::truthy (js::get (ch, "mute")));
        state.changed();
        repaint();
        return;
    }
    if (nameBounds (r).contains (p) && e.mods.isPopupMenu())
    {
        if (picked.size() > 1 && picked.count (id) != 0)
            pickedMenu();
        else
            channelMenu (r);
        return;
    }
    if (nameBounds (r).contains (p) && e.mods.isShiftDown())
    {
        // rack.js: Shift-click picks the range from the selected channel to this one
        const auto sel = js::get (state.project(), "sel").toString();
        int from = r;
        for (size_t k = 0; k < rows.size(); ++k)
            if (rows[k].id == sel)
                from = static_cast<int> (k);
        picked.clear();
        for (int k = std::min (from, r); k <= std::max (from, r); ++k)
            picked.insert (rows[static_cast<size_t> (k)].id);
        repaint();
        return;
    }
    if (nameBounds (r).contains (p) && e.mods.isCommandDown())
    {
        // rack.js: Ctrl-click adds a channel to the ones picked (or takes it out)
        if (picked.empty())
            picked.insert (js::get (state.project(), "sel").toString());
        if (picked.count (id) != 0)
            picked.erase (id);
        else
            picked.insert (id);
        repaint();
        return;
    }
    if (nameBounds (r).contains (p))
    {
        picked.clear();
        js::set (state.project(), "sel", id); // selecting is not an undo step
        state.changed();
        repaint();
        if (onAudition)
            onAudition (ch);
    }
}

void ChannelRack::mouseDrag (const juce::MouseEvent& e)
{
    if (panFromY >= 0)
    {
        scrollRows (panFromY - e.getPosition().y);
        panFromY = e.getPosition().y;
        return;
    }
    if (paintRow < 0)
        return;
    // drag to paint across steps (in the row the stroke started in, as rack.js); a right-button stroke
    // erases in any row it crosses. Every step between this point and the last is reached, however fast.
    const auto to = e.getPosition();
    const int n = std::max (1, juce::roundToInt (paintLast.getDistanceFrom (to) / 4.0));
    int lastR = -1, lastS = -1;
    for (int k = 1; k <= n; ++k)
    {
        auto q = paintLast + (to - paintLast) * k / n;
        if (! erasing)
            q.y = rowBounds (paintRow).getCentreY();
        const auto [r, s] = hitStep (q);
        if (r < 0 || s < 0 || (r == lastR && s == lastS) || (! erasing && r != paintRow))
            continue;
        lastR = r;
        lastS = s;
        const auto* steps = js::get (model::cell (pattern(), rows[static_cast<size_t> (r)].id), "steps").getArray();
        if (steps != nullptr && s < steps->size() && js::toNumber (steps->getReference (s)) != paintValue)
            setStep (r, s, paintValue, true);
    }
    paintLast = to;
}

void ChannelRack::mouseUp (const juce::MouseEvent&)
{
    paintRow = -1;
    tellStroke (true); // the stroke's last steps
    if (panFromY >= 0)
    {
        panFromY = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }
}

// the step playing now, on top of the finished picture: outlined, and a lit one flashes as it plays
void ChannelRack::paintPlayStep (juce::Graphics& g)
{
    const auto* channels = js::get (state.project(), "channels").getArray();
    const auto p = pattern();
    if (nowStep < 0 || channels == nullptr || nowStep >= static_cast<int> (js::toNumber (p, "len")) || ! g.reduceClipRegion (getLocalBounds().withTrimmedTop (barHeight + 1).withTrimmedBottom (inspHeight)))
        return;
    const float k = 1.0f - static_cast<float> ((juce::Time::getMillisecondCounterHiRes() - hitMs) / 240.0);
    for (int i = 0; i < channels->size(); ++i)
    {
        const auto cell = stepBounds (i, nowStep).toFloat();
        const auto& c = channels->getReference (i);
        if (! g.clipRegionIntersects (cell.getSmallestIntegerContainer()) || js::get (c, "type").toString() == "audio")
            continue;
        const auto data = js::get (js::get (p, "data"), js::get (c, "id").toString());
        if (js::get (data, "notes").size() > 0)
            continue;
        const auto* steps = js::get (data, "steps").getArray();
        if (k > 0 && steps != nullptr && nowStep < steps->size() && js::toNumber (steps->getReference (nowStep)) > 0)
        {
            g.setColour (juce::Colours::white.withAlpha (.4f * k));
            g.fillRoundedRectangle (cell, 5);
        }
        g.setColour (juce::Colour (0xb0ffffff));
        g.drawRoundedRectangle (cell.reduced (1), 4, 2);
    }
}

void ChannelRack::repaintColumn (int step)
{
    if (step >= 0)
        layer->moved ({ stepX (step) - 2, barHeight, 28, std::max (0, getHeight() - barHeight - inspHeight) });
}

void ChannelRack::setPlayStep (bool playing, double songStep)
{
    const double lp = playing ? model::localPos (state.project(), songStep) : -1;
    const int l = lp >= 0 ? static_cast<int> (lp) : -1;
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (l != nowStep)
    {
        repaintColumn (nowStep);
        nowStep = l;
        hitMs = now;
        repaintColumn (nowStep);
    }
    else if (nowStep >= 0 && now - hitMs < 280)
        repaintColumn (nowStep); // the flash fading
}

void ChannelRack::mouseDoubleClick (const juce::MouseEvent& e)
{
    // rack.js: double-click a name opens where its sound is made
    if (e.mods.isPopupMenu() || e.mods.isCommandDown())
        return;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const int r = static_cast<int> (i);
        if (! nameBounds (r).contains (e.getPosition()))
            continue;
        const auto id = rows[i].id;
        const auto type = js::get (model::chan (state.project(), id), "type").toString();
        const auto& f = type == "vocal" ? onOpenVocal : type == "sampler" ? onOpenSampler : type == "vst3" ? onShowPlugin : type == "audio" ? onOpenMixer : onOpenRoll;
        if (f)
            f (id);
        return;
    }
}

void ChannelRack::mouseExit (const juce::MouseEvent&)
{
    if (hoverStep >= 0)
        repaint (stepBounds (hoverRow, hoverStep).expanded (2));
    hoverRow = hoverStep = -1;
}

void ChannelRack::mouseMove (const juce::MouseEvent& e)
{
    const auto [r, s] = hitStep (e.getPosition());
    if (r != hoverRow || s != hoverStep)
    {
        if (hoverStep >= 0)
            repaint (stepBounds (hoverRow, hoverStep).expanded (2));
        hoverRow = s >= 0 ? r : -1;
        hoverStep = s;
        if (hoverStep >= 0)
            repaint (stepBounds (hoverRow, hoverStep).expanded (2));
    }
    if (! onHint)
        return;
    if (s >= 0)
        onHint ("Click to add or remove steps, drag to paint, right-click (or right-drag, across rows too) to erase. Scroll over a lit step to change its velocity; Shift-click for a soft hit.");
    else if (r >= 0 && ledBounds (r).expanded (4).contains (e.getPosition()))
        onHint ("Channel on or off. Right-click to solo it.");
    else if (r >= 0 && insBoundsOf (rowBounds (r)).contains (e.getPosition()))
        onHint ("Mixer insert " + juce::String (r + 1) + ". Click to open it in the mixer.");
    else if (r < 0 || ! nameBounds (r).contains (e.getPosition()))
        onHint ({});
    else if (r >= 0 && nameBounds (r).contains (e.getPosition()))
        onHint ("Click to select and hear it. Ctrl-click to pick several, Shift-click for a range. Double-click opens its sound (piano roll, sampler or plug-in); right-click for more.");
}

void ChannelRack::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto [r, s] = hitStep (e.getPosition());
    if (s >= 0)
    {
        auto* steps = js::get (model::cell (pattern(), rows[static_cast<size_t> (r)].id), "steps").getArray();
        const double v0 = js::toNumber (steps->getReference (s));
        if (v0 > 0)
        {
            // scroll over a lit step: velocity in tenths, 10..100%, one undo step per scroll
            state.beginGesture();
            const double v = juce::jlimit (.1, 1.0, std::round ((v0 + (w.deltaY > 0 ? .1 : -.1)) * 10) / 10);
            steps->set (s, v);
            state.changed();
            repaint (rowBounds (r));
            if (onHint)
                onHint ("Step velocity " + juce::String (juce::roundToInt (v * 100)) + "%");
            return;
        }
    }
    // otherwise scroll the rows
    scrollRows (-juce::roundToInt (w.deltaY * 120));
}

void ChannelRack::placeRowKnobs()
{
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const auto r = rowBounds (static_cast<int> (i)).translated (0, -barHeight); // (in the layer)
        rows[i].pan->setBounds (r.withX (padX + ledW + gap).withWidth (knobW).withSizeKeepingCentre (knobW, knobW));
        rows[i].vol->setBounds (r.withX (padX + ledW + gap + knobW + gap).withWidth (knobW).withSizeKeepingCentre (knobW, knobW));
    }
}

void ChannelRack::scrollRows (int px)
{
    // (the inspector bar covers the bottom: the last row scrolls up above it)
    const int content = static_cast<int> (rows.size()) * rowHeight + barHeight + 12 + inspHeight;
    const int was = scrollY;
    scrollY = juce::jlimit (0, std::max (0, content - getHeight()), scrollY + px);
    if (scrollY == was)
        return;
    placeRowKnobs();
    repaint (0, barHeight, getWidth(), std::max (0, getHeight() - barHeight - inspHeight)); // (the bars stay)
}

void ChannelRack::patternMenu (const juce::String& id)
{
    const auto& S = state.project();
    const auto p = model::pat (S, id);
    if (! js::truthy (p))
        return;
    int n = 0;
    if (auto* clips = js::get (S, "clips").getArray())
        for (auto& k : *clips)
            n += js::looseEquals (js::get (k, "p"), id) ? 1 : 0;
    const int count = js::get (S, "patterns").size();
    const auto select = [this, id] { js::set (state.project(), "cur", id); state.changed(); };
    juce::PopupMenu m;
    m.addSectionHeader (js::get (p, "name").toString());
    m.addItem ("Rename and color... (F2)", [this, select] { select(); renamePat.triggerClick(); });
    m.addItem ("Open in channel rack", [this, select] { select(); if (onShowRack) onShowRack(); });
    m.addItem ("Clone", [this, select] { select(); clonePat.triggerClick(); });
    m.addSeparator();
    m.addItem (count > 1 ? "Delete pattern" + (n > 0 ? " and its " + juce::String (n) + (n == 1 ? " clip" : " clips") : juce::String())
                         : juce::String ("Delete pattern (it's the only one)"),
               [this, id] { deletePattern (id); });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void ChannelRack::deletePattern (const juce::String& id)
{
    auto& S = state.project();
    auto* pats = js::get (S, "patterns").getArray();
    const auto p = model::pat (S, id);
    if (pats == nullptr || ! js::truthy (p))
        return;
    if (pats->size() < 2)
    {
        if (onNote)
            onNote ("A project needs at least one pattern");
        return;
    }
    state.commit();
    const int i = pats->indexOf (p);
    int n = 0;
    if (auto* clips = js::get (S, "clips").getArray())
        for (int k = clips->size(); --k >= 0;)
            if (js::looseEquals (js::get (clips->getReference (k), "p"), id))
            {
                clips->remove (k);
                ++n;
            }
    static const char* const PCOL[] { "#f0717d", "#5fd6bd", "#8193f5", "#f3a65f", "#cf86ec", "#e9cf6a", "#6fd3e2", "#f08fb5" }; // B.PCOL
    for (int k = 0; k < pats->size(); ++k) // the other patterns keep their colours (B.pcol picks by position)
        if (! js::get (pats->getReference (k), "color").isString())
            js::set (pats->getReference (k), "color", PCOL[k % 8]);
    pats->remove (i);
    if (js::looseEquals (js::get (S, "cur"), id))
        js::set (S, "cur", js::get (pats->getReference (std::min (i, pats->size() - 1)), "id"));
    state.changed();
    if (onToast)
        onToast (js::get (p, "name").toString() + " deleted" + (n > 0 ? " with its " + juce::String (n) + (n == 1 ? " clip" : " clips") : juce::String())
                 + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "Ctrl+Z brings it back");
}

void ChannelRack::changePattern (int delta)
{
    auto* pats = js::get (state.project(), "patterns").getArray();
    if (pats == nullptr || pats->isEmpty())
        return;
    int i = 0;
    for (int k = 0; k < pats->size(); ++k)
        if (js::looseEquals (js::get (pats->getReference (k), "id"), js::get (state.project(), "cur")))
            i = k;
    i = (i + delta + pats->size()) % pats->size();
    js::set (state.project(), "cur", js::get (pats->getReference (i), "id"));
    state.changed();
}

void ChannelRack::newPattern()
{
    state.commit();
    auto* pats = js::get (state.project(), "patterns").getArray();
    const int len = 16;
    auto p = model::mkPat ("Pattern " + juce::String (pats->size() + 1), len);
    pats->add (p);
    js::set (state.project(), "cur", js::get (p, "id"));
    state.changed();
}

void ChannelRack::patternSettingsChanged()
{
    static const juce::StringArray keys { "none", "shuffle", "triplet", "laid", "push", "drunk" };
    state.commit();
    auto p = model::curPat (state.project());
    js::set (p, "len", static_cast<double> (lengthBox.getSelectedId()));
    auto groove = js::get (p, "groove");
    if (! groove.isObject())
    {
        groove = js::object();
        js::set (p, "groove", groove);
    }
    js::set (groove, "type", keys[grooveBox.getSelectedId() - 1]);
    // cells follow the new length (B.cell sizes them)
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            if (js::has (js::get (p, "data"), js::get (c, "id").toString()))
                model::cell (p, js::get (c, "id").toString());
    state.changed();
}

void ChannelRack::stepTool (const juce::String& id, const std::function<void (juce::Array<juce::var>&)>& fn)
{
    state.commit();
    if (auto* a = js::get (model::cell (pattern(), id), "steps").getArray())
        fn (*a);
    state.changed();
}

void ChannelRack::channelMenu (int r)
{
    // rack.js: the channel's right-click menu, with its step tools
    const auto id = rows[static_cast<size_t> (r)].id;
    const auto ch = model::chan (state.project(), id);
    const auto name = js::get (ch, "name").toString();
    juce::PopupMenu m, steps;
    m.addSectionHeader (name);
    m.addItem ("Rename...", [this, id] { renameChannel (id); });
    const auto type = js::get (ch, "type").toString();
    if (type == "sampler")
        m.addItem ("Open in the sampler", [this, id] { if (onOpenSampler) onOpenSampler (id); });
    else if (type == "vst3")
    {
        m.addItem ("Show the plug-in's window", [this, id] { if (onShowPlugin) onShowPlugin (id); });
        if (extendChannelMenu)
            extendChannelMenu (m, id);
    }
    else if (type != "vocal")
        m.addItem ("Sample this sound", [this, id] { if (onSampleChannel) onSampleChannel (id); });
    if (type != "vocal" && type != "audio")
        m.addItem ("Change sound...", [this, id] { pickSound (id); });
    if (type != "vocal" && type != "audio")
        m.addItem ("Piano roll (F7)", [this, id] { js::set (state.project(), "sel", id); state.changed(); if (onOpenRoll) onOpenRoll (id); });
    m.addItem ("Open in the mixer", [this, id] { if (onOpenMixer) onOpenMixer (id); });
    m.addItem ("Plug-in effects...", [this, id] { if (onEffects) onEffects (id); });
    m.addSeparator();
    if (type != "vocal" && type != "audio")
    {
        // a second sound that plays the same notes, quieter
        juce::PopupMenu layers;
        const auto add = [this, id] (const juce::String& snd, int semitones)
        {
            state.commit();
            const auto c = model::layerChannel (state.project(), model::chan (state.project(), id), snd, semitones);
            state.changed();
            if (js::truthy (c) && onToast)
                onToast (js::get (c, "name").toString() + " now plays along with " + js::get (model::chan (state.project(), id), "name").toString());
        };
        const auto best = model::layerFor (type);
        if (const auto* s = model::SoundCatalog::builtIn().find (best))
        {
            layers.addItem (s->name + " (suggested)", [add, best] { add (best, 0); });
            const auto* own = model::SoundCatalog::builtIn().find (type);
            if (own == nullptr || own->kind == "synth")
                layers.addItem (s->name + ", an octave up", [add, best] { add (best, 12); });
            layers.addSeparator();
        }
        layers.addItem ("Browse and hear sounds...", [this, add, name]
        {
            SoundPicker::Request r;
            r.title = "A sound to play along with " + name;
            r.pick = [add] (const juce::String& snd) { add (snd, 0); };
            if (onPickSound)
                onPickSound (std::move (r));
        });
        addSoundMenus (layers, {}, [add] (const model::SoundInfo& s) { add (s.id, 0); });
        m.addSubMenu ("Layer with another sound", layers);
    }
    m.addItem ("Clone", [this, id] { cloneChannel (id); });
    m.addItem ("Move up", r > 0, false, [this, id] { moveChannel (id, -1); });
    m.addItem ("Move down", r + 1 < static_cast<int> (rows.size()), false, [this, id] { moveChannel (id, 1); });
    m.addItem ("Copy steps and notes (Ctrl+C)", [this, id] { copyCell (id); });
    m.addItem ("Paste steps and notes (Ctrl+V)", [this, id] { pasteCell (id); });
    m.addItem ("Clear in this pattern", [this, id]
    {
        state.commit();
        if (auto* o = js::get (pattern(), "data").getDynamicObject())
            o->removeProperty (id);
        state.changed();
        repaint();
    });
    m.addItem ("Delete", [this, id] { deleteChannel (id); });
    m.addItem ("Delete all channels", rows.size() > 1, false, [this] { clearAll(); });
    const auto every = [] (int n) { return [n] (juce::Array<juce::var>& a) { for (int i = 0; i < a.size(); ++i) a.set (i, i % n == 0 ? 1.0 : 0.0); }; };
    steps.addItem ("Shift left", [this, id] { stepTool (id, [] (auto& a) { if (! a.isEmpty()) { auto v = a.removeAndReturn (0); a.add (v); } }); });
    steps.addItem ("Shift right", [this, id] { stepTool (id, [] (auto& a) { if (! a.isEmpty()) { auto v = a.removeAndReturn (a.size() - 1); a.insert (0, v); } }); });
    steps.addItem ("Reverse", [this, id] { stepTool (id, [] (auto& a) { std::reverse (a.begin(), a.end()); }); });
    steps.addItem ("Fill every 2 steps", [this, id, every] { stepTool (id, every (2)); });
    steps.addItem ("Fill every 4 steps", [this, id, every] { stepTool (id, every (4)); });
    steps.addItem ("Fill every 8 steps", [this, id, every] { stepTool (id, every (8)); });
    steps.addItem ("Accent the beats", [this, id] { stepTool (id, [] (auto& a) { for (int i = 0; i < a.size(); ++i) if (js::toNumber (a[i]) != 0) a.set (i, i % 4 == 0 ? 1.0 : .6); }); });
    steps.addItem ("Humanize velocity", [this, id] { stepTool (id, [] (auto& a)
    {
        juce::Random rnd;
        for (int i = 0; i < a.size(); ++i)
            if (const double v = js::toNumber (a[i]); v != 0)
                a.set (i, juce::jlimit (.3, 1.0, std::round (v * (.72 + rnd.nextDouble() * .28) * 100) / 100));
    }); });
    steps.addItem ("Reset velocity", [this, id] { stepTool (id, [] (auto& a) { for (int i = 0; i < a.size(); ++i) if (js::toNumber (a[i]) != 0) a.set (i, 1.0); }); });
    steps.addItem ("Clear steps", [this, id] { stepTool (id, [] (auto& a) { for (int i = 0; i < a.size(); ++i) a.set (i, 0.0); }); });
    m.addSubMenu ("Steps", steps);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (nameBounds (r))));
}

void ChannelRack::renameChannel (const juce::String& id)
{
    auto* w = new juce::AlertWindow ("Rename channel", {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", js::get (model::chan (state.project(), id), "name").toString());
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim();
        if (r == 1 && name.isNotEmpty())
        {
            state.commit();
            auto ch = model::chan (state.project(), id);
            if (name != js::get (ch, "name").toString())
                js::set (ch, "ownName", true); // (yours: it stays when the sound changes)
            js::set (ch, "name", name);
            state.changed();
        }
    }), true);
}

void ChannelRack::changeSound (const juce::String& id, const juce::String& soundId) { setSound (id, soundId); }

void ChannelRack::pickSound (const juce::String& id)
{
    const auto ch = model::chan (state.project(), id);
    if (! js::truthy (ch) || ! onPickSound)
        return;
    SoundPicker::Request r;
    r.title = "Sound for " + js::get (ch, "name").toString();
    r.current = js::get (ch, "type").toString();
    r.pick = [this, id] (const juce::String& snd)
    {
        const auto was = js::get (model::chan (state.project(), id), "name").toString();
        const auto type = js::get (model::chan (state.project(), id), "type").toString();
        setSound (id, snd);
        if (const auto* s = model::SoundCatalog::builtIn().find (snd); s != nullptr && type != snd && onToast)
            onToast (was + " now plays " + s->name);
    };
    r.pickMine = [this, id] (const juce::String& item) { if (onDropLib) onDropLib ({ item }, id); };
    r.tryOut = [this, id] (const juce::String& snd) { trySound (id, snd); };
    onPickSound (std::move (r));
}

// The channel plays another sound for now, in the beat (no undo step); an empty id gives it back what it had.
void ChannelRack::trySound (const juce::String& id, const juce::String& soundId)
{
    auto ch = model::chan (state.project(), id);
    auto* o = ch.getDynamicObject();
    if (o == nullptr)
        return;
    if (soundId.isEmpty())
    {
        if (auto* was = tried.getDynamicObject())
        {
            o->getProperties() = was->getProperties();
            tried = juce::var();
            state.changed();
        }
        return;
    }
    if (tried.isVoid())
        tried = js::deepCopy (ch);
    if (const auto* s = model::SoundCatalog::builtIn().find (soundId))
    {
        js::set (ch, "type", s->id);
        js::set (ch, "color", s->color);
        o->removeProperty ("smp");
        state.changed();
    }
}

void ChannelRack::syncInspector()
{
    const auto ch = model::chan (state.project(), js::get (state.project(), "sel"));
    const auto* snd = js::truthy (ch) ? model::SoundCatalog::builtIn().find (js::get (ch, "type").toString()) : nullptr;
    for (auto* b : { &soundPrev, &soundNext })
        b->setVisible (snd != nullptr); // (a built-in sound: not a sampler, vocal, audio track or plug-in)
    const auto type = js::get (ch, "type").toString();
    soundName.setVisible (js::truthy (ch));
    soundName.setButtonText (snd != nullptr ? snd->name
                             : type == "sampler" ? juce::String ("Sampler...")
                             : type == "vocal"   ? juce::String ("Vocal studio...")
                             : type == "vst3"    ? juce::String ("Plug-in window...")
                             : type == "audio"   ? juce::String ("Mixer...")
                                                 : juce::String());
    soundName.setTooltip (snd != nullptr ? juce::String ("The sound this channel plays. The arrows flip through similar sounds (hear them in the beat while it plays); click the name to hear and choose from every sound.")
                          : type == "sampler" ? juce::String ("Trim, fade, tune, stretch to the tempo, loop and chop this sample")
                          : type == "vocal"   ? juce::String ("Record, import, auto-tune and change the voice (F8)")
                          : type == "vst3"    ? juce::String ("The plug-in's own window")
                                              : juce::String ("Its level, EQ and effects"));
    // rack.js insp: a drum has no attack, and its release is its decay
    const bool synth = snd == nullptr || snd->kind != "drum";
    for (auto& k : insp)
    {
        if (juce::String (k.key) == "att")
            k.knob->setVisible (! rows.empty() && synth);
        if (juce::String (k.key) == "rel")
            k.label = synth ? "Release" : "Decay";
    }
    repaint (getLocalBounds().removeFromBottom (inspHeight));
    clearBtn.setEnabled (! rows.empty());
    stepToolsBtn.setVisible (js::truthy (ch) && stepToolsBtn.getWidth() > 0);
    deleteBtn.setVisible (js::truthy (ch) && deleteBtn.getWidth() > 0);
}

void ChannelRack::stepSound (int delta)
{
    // B.stepSound: the next or previous sound of its category, wrapping; the hint says which
    const auto id = js::get (state.project(), "sel").toString();
    const auto type = js::get (model::chan (state.project(), id), "type").toString();
    const auto& cat = model::SoundCatalog::builtIn();
    const auto* snd = cat.find (type);
    if (snd == nullptr)
        return;
    const auto ids = cat.inCategory (snd->cat);
    if (ids.empty())
        return;
    int i = 0;
    for (size_t k = 0; k < ids.size(); ++k)
        if (ids[k]->id == type)
            i = static_cast<int> (k);
    const int n = static_cast<int> (ids.size());
    const auto* next = ids[static_cast<size_t> (((i + delta) % n + n) % n)];
    changeSound (id, next->id);
    if (onHint)
        onHint (next->name + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + next->cat + " " + juce::String (((i + delta) % n + n) % n + 1) + " of " + juce::String (n));
}

void ChannelRack::setSound (const juce::String& id, const juce::String& soundId)
{
    // B.setSound: the channel keeps its steps, notes and mixer settings; its sound, colour and name change (a name you
    // gave it yourself stays)
    const auto* S = model::SoundCatalog::builtIn().find (soundId);
    auto ch = model::chan (state.project(), id);
    const auto type = js::get (ch, "type").toString();
    if (S == nullptr || ! js::truthy (ch) || type == soundId || type == "vocal")
        return;
    state.commit();
    model::renameToSound (ch, S->name);
    js::set (ch, "type", soundId);
    js::set (ch, "color", S->color);
    if (auto* o = ch.getDynamicObject())
        o->removeProperty ("smp");
    state.changed();
    if (onAudition)
        onAudition (ch);
}

void ChannelRack::addChannelOf (const juce::String& soundId)
{
    // B.addChannel
    if (model::SoundCatalog::builtIn().find (soundId) == nullptr)
        return;
    state.commit();
    auto ch = model::mkCh (soundId);
    js::get (state.project(), "channels").getArray()->add (ch);
    js::set (state.project(), "sel", js::get (ch, "id"));
    state.changed();
    if (onAudition)
        onAudition (ch);
    if (onToast)
        onToast (js::get (ch, "name").toString() + " added");
}

bool ChannelRack::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("snd:") || s.startsWith ("lib:");
}

void ChannelRack::itemDragMove (const SourceDetails& d)
{
    const int r = hitRow (d.localPosition);
    if (r != dropRow)
    {
        dropRow = r;
        repaint();
    }
}

void ChannelRack::itemDragExit (const SourceDetails&)
{
    dropRow = -2;
    repaint();
}

void ChannelRack::itemDropped (const SourceDetails& d)
{
    dropRow = -2;
    repaint();
    const int r = hitRow (d.localPosition);
    const auto ch = r >= 0 && r < static_cast<int> (rows.size()) ? model::chan (state.project(), rows[static_cast<size_t> (r)].id) : juce::var();
    const bool onChannel = js::truthy (ch) && js::get (ch, "type").toString() != "vocal";
    const auto s = d.description.toString();
    if (s.startsWith ("lib:"))
    {
        // rack.js: onto a channel (it becomes a sampler with that sound, any more as new samplers), or each as a new sampler
        if (onDropLib)
            onDropLib (juce::StringArray::fromTokens (s.substring (4), ",", {}), onChannel ? js::get (ch, "id").toString() : juce::String());
        return;
    }
    const auto snd = s.substring (4);
    const auto* S = model::SoundCatalog::builtIn().find (snd);
    if (S == nullptr)
        return;
    if (onChannel)
    {
        setSound (js::get (ch, "id").toString(), snd);
        if (onToast)
            onToast (js::get (model::chan (state.project(), js::get (ch, "id").toString()), "name").toString() + " now plays " + S->name);
    }
    else
        addChannelOf (snd);
}

void ChannelRack::paintOverChildren (juce::Graphics& g)
{
    if (dropRow == -2)
        return;
    const auto mint = juce::Colour (0xff52e0c4);
    if (dropRow >= 0)
    {
        g.setColour (mint.withAlpha (.12f));
        g.fillRect (rowBounds (dropRow));
        g.setColour (mint);
        g.drawRect (rowBounds (dropRow).reduced (1), 2);
    }
    else
    {
        g.setColour (mint.withAlpha (.6f));
        g.drawRect (getLocalBounds().withTrimmedTop (barHeight).reduced (2), 2);
    }
}

void ChannelRack::cloneChannel (const juce::String& id)
{
    if (onSyncPlugins)
        onSyncPlugins(); // (the copy's plug-ins start as they are set now)
    if (! batch)
        state.commit();
    auto* chans = js::get (state.project(), "channels").getArray();
    const auto src = model::chan (state.project(), id);
    auto copy = js::deepCopy (src);
    const auto newId = model::nid();
    js::set (copy, "id", newId);
    js::set (copy, "name", js::get (src, "name").toString() + " 2");
    chans->insert (chans->indexOf (src) + 1, copy);
    if (auto* pats = js::get (state.project(), "patterns").getArray())
        for (auto& p : *pats)
            if (js::has (js::get (p, "data"), id))
                js::set (js::get (p, "data"), newId, js::deepCopy (js::get (js::get (p, "data"), id)));
    if (auto* pats = js::get (state.project(), "patterns").getArray())
        for (auto& p : *pats)
            if (js::has (js::get (p, "mix"), id))
                js::set (js::get (p, "mix"), newId, js::deepCopy (js::get (js::get (p, "mix"), id)));
    state.changed();
}

void ChannelRack::moveChannel (const juce::String& id, int delta)
{
    if (! batch)
        state.commit();
    auto* chans = js::get (state.project(), "channels").getArray();
    const int i = chans->indexOf (model::chan (state.project(), id));
    if (i >= 0 && i + delta >= 0 && i + delta < chans->size())
        chans->swap (i, i + delta);
    state.changed();
}

void ChannelRack::deleteChannel (const juce::String& id)
{
    // rack.js delCh: its cells in every pattern, ducks that follow it and its automation go too
    if (! batch)
        state.commit();
    auto& S = state.project();
    auto* chans = js::get (S, "channels").getArray();
    const auto ch = model::chan (S, id);
    const auto name = js::get (ch, "name").toString();
    chans->removeFirstMatchingValue (ch);
    // rack.js dropTakes: a vocal track's takes go with it, and their clips in the playlist
    if (auto* takes = js::get (S, "takes").getArray())
    {
        for (int i = takes->size(); --i >= 0;)
            if (js::get (takes->getReference (i), "ch").toString() == id)
                takes->remove (i);
        if (auto* clips = js::get (S, "clips").getArray())
            for (int i = clips->size(); --i >= 0;)
                if (const auto a = js::get (clips->getReference (i), "a"); js::truthy (a) && ! js::truthy (model::take (S, a)))
                    clips->remove (i);
    }
    if (auto* pats = js::get (S, "patterns").getArray())
        for (auto& p : *pats)
        {
            js::remove (js::get (p, "data"), id);
            if (js::get (p, "mix").isObject())
                js::remove (js::get (p, "mix"), id);
        }
    for (auto& s : model::mixStrips (S))
        if (js::get (js::get (s.mix, "duck"), "src").toString() == id)
            js::set (s.mix, "duck", juce::var());
    for (auto& c : *chans)
        if (js::get (js::get (c, "duck"), "src").toString() == id)
            js::set (c, "duck", juce::var());
    if (auto* autos = js::get (S, "autos").getArray())
        for (int i = autos->size(); --i >= 0;)
            if (model::channelOfStrip (js::get (autos->getReference (i), "ch").toString()) == id)
                autos->remove (i);
    js::set (S, "sel", chans->isEmpty() ? juce::var() : js::get (chans->getReference (0), "id"));
    if (batch)
        return; // (the group action tells, once)
    state.changed();
    if (onToast)
        onToast (name + " deleted: Ctrl+Z brings it back");
}

void ChannelRack::clearAll()
{
    juce::StringArray ids;
    if (const auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            ids.add (js::get (c, "id").toString());
    if (ids.isEmpty())
        return;
    state.commit();
    batch = true;
    for (auto& id : ids)
        deleteChannel (id);
    batch = false;
    picked.clear();
    state.changed();
    repaint();
    if (onToast)
        onToast (ids.size() == 1 ? juce::String ("The channel is deleted: Ctrl+Z brings it back") : juce::String (ids.size()) + " channels deleted: Ctrl+Z brings them back");
}

void ChannelRack::addChannelMenu()
{
    // every sound with a preview, or straight from a menu of the categories
    juce::PopupMenu menu;
    menu.addItem ("Browse and hear sounds...", [this]
    {
        SoundPicker::Request r;
        r.title = "Add a channel";
        r.pick = [this] (const juce::String& snd) { addChannelOf (snd); };
        r.pickMine = [this] (const juce::String& item) { if (onDropLib) onDropLib ({ item }, {}); };
        if (onPickSound)
            onPickSound (std::move (r));
    });
    menu.addSeparator();
    addSoundMenus (menu, {}, [this] (const model::SoundInfo& s)
    {
        state.commit();
        auto ch = model::mkCh (s.id);
        js::get (state.project(), "channels").getArray()->add (ch);
        js::set (state.project(), "sel", js::get (ch, "id"));
        state.changed();
        if (onAudition)
            onAudition (ch);
    });
    menu.addSeparator();
    menu.addItem ("Audio track (a guitar, keys or a line in)", [this]
    {
        state.commit();
        int n = 1;
        for (auto& c : *js::get (state.project(), "channels").getArray())
            n += js::get (c, "type").toString() == "audio" ? 1 : 0;
        auto ch = model::mkAudio (n == 1 ? juce::String ("Audio") : "Audio " + juce::String (n));
        js::get (state.project(), "channels").getArray()->add (ch);
        js::set (state.project(), "sel", js::get (ch, "id"));
        state.changed();
        if (onToast)
            onToast (js::get (ch, "name").toString() + " added: click its circle to arm it, then press Record");
    });
    if (extendAddMenu)
        extendAddMenu (menu);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addChannel));
}
namespace
{
// B.CB.cells: the steps and notes of one or more channels, copied (kept while the app runs)
std::vector<juce::var> copiedCells;
}

void ChannelRack::copyCell (const juce::String& id)
{
    // rack.js copyCells: the picked channels (in their order), else this one
    std::vector<juce::String> ids;
    if (picked.size() > 1 && picked.count (id) != 0)
    {
        for (auto& row : rows)
            if (picked.count (row.id) != 0)
                ids.push_back (row.id);
    }
    else
        ids.push_back (id);
    copiedCells.clear();
    for (auto& c : ids)
        copiedCells.push_back (js::deepCopy (model::cell (pattern(), c)));
    if (onNote)
        onNote ("Copied the steps and notes of " + (ids.size() == 1 ? js::get (model::chan (state.project(), ids[0]), "name").toString() : juce::String (static_cast<int> (ids.size())) + " channels")
                + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "select a channel and press Ctrl+V");
}

void ChannelRack::pasteCell (const juce::String& id)
{
    // rack.js pasteCells: one copied channel goes onto every picked one; several go onto as many, in order
    if (copiedCells.empty())
    {
        if (onNote)
            onNote ("Nothing to paste" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "copy a channel with Ctrl+C first");
        return;
    }
    std::vector<juce::String> targets;
    if (picked.size() > 1 && picked.count (id) != 0)
    {
        for (auto& row : rows)
            if (picked.count (row.id) != 0)
                targets.push_back (row.id);
    }
    else
        targets.push_back (id);
    const size_t n = copiedCells.size() == 1 ? targets.size() : std::min (copiedCells.size(), targets.size());
    state.commit();
    for (size_t i = 0; i < n; ++i)
        js::set (js::get (pattern(), "data"), targets[i], js::deepCopy (copiedCells[copiedCells.size() == 1 ? 0 : i]));
    state.changed();
    repaint();
    if (onToast)
        onToast ("Pasted into " + (n == 1 ? js::get (model::chan (state.project(), targets[0]), "name").toString() : juce::String (static_cast<int> (n)) + " channels"));
}

bool ChannelRack::handleKey (const juce::KeyPress& key)
{
    const auto sel = js::get (state.project(), "sel").toString();
    int r = -1;
    for (size_t k = 0; k < rows.size(); ++k)
        if (rows[k].id == sel)
            r = static_cast<int> (k);
    if (r < 0)
        return false;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && key.getKeyCode() == 'A')
    {
        picked.clear();
        for (auto& row : rows)
            picked.insert (row.id);
        repaint();
        return true;
    }
    if ((mods.isCommandDown() && key.getKeyCode() == 'D') || (key == juce::KeyPress::escapeKey && ! picked.empty()))
    {
        picked.clear();
        repaint();
        return true;
    }
    if (picked.size() > 1 && (key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey)))
    {
        state.commit();
        batch = true;
        const auto n = picked.size();
        for (auto id : picked)
            deleteChannel (id);
        batch = false;
        picked.clear();
        state.changed();
        if (onToast)
            onToast (juce::String (n) + " channels deleted: Ctrl+Z brings them back");
        return true;
    }
    if (picked.size() > 1 && mods.isAltDown() && (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)))
    {
        // the group moves together, in its order (the first in the way of the edge stops it)
        const int d = key.isKeyCode (juce::KeyPress::upKey) ? -1 : 1;
        std::vector<juce::String> order;
        for (auto& row : rows)
            if (picked.count (row.id) != 0)
                order.push_back (row.id);
        if (d > 0)
            std::reverse (order.begin(), order.end());
        state.commit();
        batch = true;
        for (auto& id : order)
            moveChannel (id, d);
        batch = false;
        state.changed();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'C')
    {
        copyCell (picked.size() > 1 && picked.count (sel) == 0 ? *picked.begin() : sel); // (the group when several are picked)
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'V')
    {
        pasteCell (picked.size() > 1 && picked.count (sel) == 0 ? *picked.begin() : sel); // (the group when several are picked)
        return true;
    }
    if (mods.isAltDown() && (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)))
    {
        moveChannel (sel, key.isKeyCode (juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::deleteKey) || key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        deleteChannel (sel);
        return true;
    }
    if (! mods.isAnyModifierKeyDown() && (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)))
    {
        const int to = juce::jlimit (0, static_cast<int> (rows.size()) - 1, r + (key.isKeyCode (juce::KeyPress::upKey) ? -1 : 1));
        js::set (state.project(), "sel", rows[static_cast<size_t> (to)].id);
        state.changed();
        // keep it in view
        const auto b = rowBounds (to);
        if (b.getY() < barHeight)
            scrollRows (b.getY() - barHeight - 4);
        else if (b.getBottom() > getHeight() - inspHeight)
            scrollRows (b.getBottom() - (getHeight() - inspHeight) + 4);
        repaint();
        return true;
    }
    return false;
}
void ChannelRack::pickedMenu()
{
    // rack.js: the picked channels' menu
    std::vector<juce::String> ids;
    for (auto& row : rows)
        if (picked.count (row.id) != 0)
            ids.push_back (row.id);
    const int n = static_cast<int> (ids.size());
    bool anyOn = false;
    for (auto& id : ids)
        anyOn = anyOn || ! js::truthy (js::get (model::chan (state.project(), id), "mute"));
    juce::PopupMenu m;
    m.addSectionHeader (juce::String (n) + " channels");
    const auto group = [this] (std::function<void()> f)
    {
        state.commit();
        batch = true;
        f();
        batch = false;
        state.changed();
        repaint();
    };
    m.addItem ("Move up (Alt+Up)", [this] { handleKey (juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::altModifier, 0)); });
    m.addItem ("Move down (Alt+Down)", [this] { handleKey (juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0)); });
    m.addItem ((anyOn ? "Mute " : "Unmute ") + juce::String (n) + " channels", [this, ids, anyOn, group]
    {
        group ([this, ids, anyOn] { for (auto& id : ids) js::set (model::chan (state.project(), id), "mute", anyOn); });
    });
    m.addItem ("Clone " + juce::String (n) + " channels", [this, ids, group] { group ([this, ids] { for (auto& id : ids) cloneChannel (id); }); });
    m.addItem ("Copy their steps and notes (Ctrl+C)", [this, first = ids.front()] { copyCell (first); });
    m.addItem ("Paste steps and notes (Ctrl+V)", [this, first = ids.front()] { pasteCell (first); });
    m.addItem ("Clear them in this pattern", [this, ids, group]
    {
        group ([this, ids]
        {
            if (auto* o = js::get (pattern(), "data").getDynamicObject())
                for (auto& id : ids)
                    o->removeProperty (id);
        });
    });
    m.addSeparator();
    m.addItem ("Delete " + juce::String (n) + " channels", [this] { handleKey (juce::KeyPress (juce::KeyPress::deleteKey)); });
    m.addItem ("Deselect (Ctrl+D)", [this] { picked.clear(); repaint(); });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}
} // namespace bb::ui
