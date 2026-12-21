#include "ui/VocalView.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/VocalPresets.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>

namespace bb::ui
{
namespace
{
const juce::Colour mint (0xff5fd6bd);
struct Def { const char* key; const char* label; double min, max, step; int fmt; const char* help; };
// fmt: 0 percent, 1 semitones, 2 retune speed, 3 natural vibrato, 4 Hz, 5 tone, 6 -dB of 30, 7 -dB of 40, 8 breaths, 9 low cut, 10 off-or-percent
const std::vector<Def> tuneDefs {
    { "tune.speed", "Retune speed", 0, .2, .005, 2, "How fast notes snap to the scale. Instant gives the hard, robotic auto-tune sound; 50 to 120 ms keeps it natural." },
    { "tune.amt", "Amount", 0, 1, .01, 0, "How much of the correction is used" },
    { "tune.human", "Humanize", 0, 1, .01, 0, "Long notes are tuned more gently, so they keep their natural drift" },
    { "tune.flex", "Flex-tune", 0, 1, .01, 10, "Leaves a note alone when you sing it far from the scale note on purpose" },
    { "tune.natvib", "Natural vibrato", 0, 2, .01, 3, "Your own vibrato: 0% irons it flat, 100% keeps it, 200% makes it twice as wide" } };
const std::vector<Def> voiceDefs {
    { "fx.pitch", "Pitch", -12, 12, 1, 1, "Moves the voice up or down in semitones while keeping its character" },
    { "fx.formant", "Formant", -12, 12, .5, 1, "Changes the size of the voice: up sounds smaller, down bigger and deeper" },
    { "fx.octave", "Octave down", 0, 1, .01, 0, "Adds a copy an octave lower" },
    { "fx.octup", "Octave up", 0, 1, .01, 0, "Adds a copy an octave higher" },
    { "fx.robot", "Robot", 0, 1, .01, 0, "Flattens the melody onto one note" },
    { "fx.vocoder", "Vocoder", 0, 1, .01, 0, "Your voice played by a synth that follows the tuned melody" },
    { "fx.whisper", "Whisper", 0, 1, .01, 0, "Turns singing into breath" },
    { "fx.growl", "Growl", 0, 1, .01, 0, "Distortion and grit" },
    { "fx.crush", "Bitcrush", 0, 1, .01, 0, "Digital grit: the sound is rounded to fewer bits" },
    { "fx.radio", "Radio", 0, 1, .01, 0, "Thin, band-limited sound like a phone or radio" },
    { "fx.alien", "Alien", 0, 1, .01, 0, "Metallic ring modulation" },
    { "fx.vib", "Vibrato", 0, 1, .01, 0, "Adds vibrato to long notes" },
    { "fx.vibRate", "Vibrato speed", 3, 9, .1, 4, "How fast the added vibrato wobbles" },
    { "fx.double", "Doubler", 0, 1, .01, 0, "Two slowly wandering copies, one left and one right" },
    { "fx.comp", "Compress", 0, 1, .01, 0, "Evens out loud and quiet parts so the vocal sits on top" },
    { "fx.deess", "De-esser", 0, 1, .01, 10, "Tames sharp s, t and sh sounds" },
    { "fx.air", "Air", 0, 1, .01, 10, "A lift on the very top for a breathy sheen" },
    { "fx.tone", "Tone", -1, 1, .01, 5, "Darker or brighter" } };
const std::vector<Def> harmDefs {
    { "harm.level", "Level", 0, 1, .01, 0, "How loud the harmony voices are next to the lead" },
    { "harm.width", "Width", 0, 1, .01, 0, "How far left and right the harmony voices spread" },
    { "harm.loose", "Loose", 0, 1, .01, 0, "Makes them sound like other singers: a little early or late, a touch off pitch" } };
const std::vector<Def> cleanDefs {
    { "clean.amt", "Reduction", 0, 1, .01, 6, "How far background noise is turned down" },
    { "clean.sens", "Sensitivity", 0, 1, .01, 0, "How much counts as noise" },
    { "clean.gate", "Gate", 0, 1, .01, 7, "Turns the gaps between phrases down further" },
    { "clean.breath", "Breaths", 0, 1, .01, 8, "Turns breaths down; consonants next to the singing are left alone" },
    { "clean.low", "Low cut", 0, 200, 5, 9, "Removes rumble, handling noise and mic thumps below this" } };
juce::String fmt (int f, double v)
{
    const auto pct = [] (double x) { return juce::String (juce::roundToInt (x * 100)) + "%"; };
    switch (f)
    {
        case 1: return (v > 0 ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 1e-9 ? 0 : 1) + " st";
        case 2: return v < .003 ? juce::String ("Instant") : juce::String (juce::roundToInt (v * 1000)) + " ms";
        case 3: return v < .02 ? juce::String ("Removed") : std::abs (v - 1) < .02 ? juce::String ("Kept") : pct (v);
        case 4: return juce::String (v, 1) + " Hz";
        case 5: return std::abs (v) < .02 ? juce::String ("Neutral") : v < 0 ? "Darker " + pct (-v) : "Brighter " + pct (v);
        case 6: return v < .01 ? juce::String ("Off") : "-" + juce::String (juce::roundToInt (v * 30)) + " dB";
        case 7: return v < .01 ? juce::String ("Off") : "-" + juce::String (juce::roundToInt (v * 40)) + " dB";
        case 8: return v < .01 ? juce::String ("Off") : "-" + juce::String (juce::roundToInt (-20 * std::log10 (1 - v * .92))) + " dB";
        case 9: return v < 1 ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " Hz";
        case 10: return v < .01 ? juce::String ("Off") : pct (v);
        default: return pct (v);
    }
}
juce::var getK (const juce::var& ch, const juce::String& k)
{
    return js::get (js::get (js::get (ch, "vox"), k.upToFirstOccurrenceOf (".", false, false)), k.fromFirstOccurrenceOf (".", false, false));
}

class SliderRow final : public juce::Component
{
public:
    SliderRow (const Def& d, double v, std::function<void (double)> set) : def (d), onSet (std::move (set))
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRange (d.min, d.max, d.step);
        s.setValue (v, juce::dontSendNotification);
        s.setTooltip (d.help);
        s.onValueChange = [this] { onSet (s.getValue()); repaint(); };
        addAndMakeVisible (s);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawText (def.label, 0, 0, getWidth() - 100, 16, juce::Justification::centredLeft, true);
        g.setColour (colours::ink);
        g.drawText (fmt (def.fmt, s.getValue()), getWidth() - 110, 0, 110, 16, juce::Justification::centredRight, false);
    }
    void resized() override { s.setBounds (0, 16, getWidth(), 18); }
    Def def;
    juce::Slider s;
    std::function<void (double)> onSet;
};
} // namespace

VocalView::VocalView (model::ProjectState& st) : state (st)
{
    trackBox.setTooltip ("The vocal track shown here");
    trackBox.onChange = [this]
    {
        int i = 1;
        for (auto& c : *js::get (state.project(), "channels").getArray())
            if (js::get (c, "type").toString() == "vocal" && i++ == trackBox.getSelectedId())
                shown = js::get (c, "id").toString();
        refresh();
    };
    newTrack.onClick = [this]
    {
        state.commit();
        int n = 1;
        for (auto& c : *js::get (state.project(), "channels").getArray())
            n += js::get (c, "type").toString() == "vocal" ? 1 : 0;
        auto c = model::mkVocal (n == 1 ? juce::String ("Vocals") : "Vocals " + juce::String (n));
        js::get (state.project(), "channels").getArray()->add (c);
        shown = js::get (c, "id").toString();
        state.changed();
        if (onToast)
            onToast (js::get (c, "name").toString() + " added" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "record or import a vocal", {});
    };
    rec.setTooltip ("Record a take on this track (the song plays along after the count-in)");
    rec.onClick = [this] { if (onRecord) onRecord (js::get (track(), "id").toString()); };
    import.setTooltip ("Bring in a vocal from an audio file");
    import.onClick = [this] { if (onImport) onImport (js::get (track(), "id").toString()); };
    hold.setTooltip ("Hold to hear the takes as they were recorded");
    hold.onStateChange = [this]
    {
        static bool was = false;
        if (hold.isDown() != was && onHoldOriginal)
            onHoldOriginal (hold.isDown());
        was = hold.isDown();
    };
    for (auto [k, n] : { std::pair<const char*, const char*> { "tune", "Auto-tune" }, { "voice", "Voice" }, { "harm", "Harmony" }, { "clean", "Noise cancel" } })
    {
        auto* b = tabs.add (new juce::TextButton (n));
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
        b->onClick = [this, key = juce::String (k)] { tab = key; builtFor = {}; refresh(); };
        addAndMakeVisible (b);
    }
    presetBox.setTooltip ("Presets set the voice (tuning style, voice changer, harmonies); the key, the notes and noise cancel stay as they are");
    presetBox.onChange = [this] { if (presetBox.getSelectedId() > 0) applyPreset (presetBox.getSelectedId() - 1); };
    prevPreset.setTooltip ("Previous preset");
    nextPreset.setTooltip ("Next preset");
    const auto step = [this] (int d)
    {
        const auto& list = model::vocalPresets();
        const auto cur = js::get (js::get (track(), "vox"), "preset").toString();
        int i = -1;
        for (int k = 0; k < list.size(); ++k)
            if (js::get (list[k], "name").toString() == cur)
                i = k;
        applyPreset (((i < 0 ? (d > 0 ? -1 : 0) : i) + d + list.size()) % list.size());
    };
    prevPreset.onClick = [step] { step (-1); };
    nextPreset.onClick = [step] { step (1); };
    for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &prevPreset, &nextPreset })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &trackBox, &newTrack, &rec, &import, &hold })
        addAndMakeVisible (c);
    takesView.setViewedComponent (&takesList, false);
    panelView.setViewedComponent (&panel, false);
    takesView.setScrollBarsShown (true, false);
    panelView.setScrollBarsShown (true, false);
    addAndMakeVisible (takesView);
    addAndMakeVisible (panelView);
    startTimerHz (15);
    refresh();
}

VocalView::~VocalView() { stopTimer(); }

juce::var VocalView::track() const
{
    const auto& S = state.project();
    juce::var first;
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "vocal")
            {
                if (js::get (c, "id").toString() == shown)
                    return c;
                if (! js::truthy (first))
                    first = c;
            }
    return first;
}

void VocalView::set (const juce::String& key, const juce::var& v, bool gesture)
{
    auto ch = track();
    if (! js::truthy (ch))
        return;
    if (gesture)
        state.beginGesture();
    else
        state.commit();
    auto part = js::get (js::get (ch, "vox"), key.upToFirstOccurrenceOf (".", false, false));
    js::set (part, key.fromFirstOccurrenceOf (".", false, false), v);
    // the preset name turns to Custom when a sound setting changes (vocals.js custom)
    if (! key.startsWith ("clean") && key != "tune.key" && key != "tune.scale" && key != "tune.notes")
        js::set (js::get (ch, "vox"), "preset", "Custom");
    state.changed();
}

void VocalView::applyPreset (int index)
{
    auto ch = track();
    const auto& list = model::vocalPresets();
    if (! js::truthy (ch) || index < 0 || index >= list.size())
        return;
    state.commit();
    model::vocalPresetInto (ch, list[index]);
    state.changed();
    builtFor = {};
    refresh();
    if (onToast)
        onToast (js::get (ch, "name").toString() + ": " + js::get (list[index], "name").toString(), {});
}

void VocalView::refresh()
{
    trackBox.clear (juce::dontSendNotification);
    const auto ch = track();
    int i = 0;
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "vocal")
            {
                trackBox.addItem (js::get (c, "name").toString(), ++i);
                if (js::get (c, "id").toString() == js::get (ch, "id").toString())
                    trackBox.setSelectedId (i, juce::dontSendNotification);
            }
    if (i == 0)
        trackBox.addItem ("No vocal track yet", 1000);
    rec.setButtonText (isRecording && isRecording() ? "Stop" : "Record");
    presetBox.clear (juce::dontSendNotification);
    {
        const auto& list = model::vocalPresets();
        const auto cur = js::get (js::get (ch, "vox"), "preset").toString();
        juce::String cat;
        for (int k = 0; k < list.size(); ++k)
        {
            if (js::get (list[k], "cat").toString() != cat)
                presetBox.addSectionHeading (cat = js::get (list[k], "cat").toString());
            presetBox.addItem (js::get (list[k], "name").toString(), k + 1);
            if (js::get (list[k], "name").toString() == cur)
                presetBox.setSelectedId (k + 1, juce::dontSendNotification);
        }
        if (presetBox.getSelectedId() == 0)
            presetBox.setText (cur.isNotEmpty() ? cur : juce::String ("Custom"), juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &prevPreset, &nextPreset })
            c->setEnabled (js::truthy (ch));
    }
    for (int t = 0; t < tabs.size(); ++t)
        tabs[t]->setToggleState ((t == 0 && tab == "tune") || (t == 1 && tab == "voice") || (t == 2 && tab == "harm") || (t == 3 && tab == "clean"), juce::dontSendNotification);
    // rebuilt when the track, tab or takes change shape (not while a slider is dragged)
    juce::String key = js::get (ch, "id").toString() + tab + juce::JSON::toString (js::get (state.project(), "takes"), true)
                     + js::get (js::get (js::get (ch, "vox"), "tune"), "on").toString() + js::get (js::get (js::get (ch, "vox"), "clean"), "on").toString()
                     + js::get (js::get (js::get (ch, "vox"), "harm"), "a").toString() + js::get (js::get (js::get (ch, "vox"), "harm"), "b").toString();
    if (key != builtFor && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        builtFor = key;
        rebuild();
    }
    resized();
    repaint();
}

void VocalView::rebuild()
{
    items.clear();
    takeItems.clear();
    panel.removeAllChildren();
    takesList.removeAllChildren();
    const auto ch = track();
    if (! js::truthy (ch))
        return;
    // the takes
    int y = 0;
    if (auto* takes = js::get (state.project(), "takes").getArray())
        for (auto& t : *takes)
            if (js::get (t, "ch").toString() == js::get (ch, "id").toString())
            {
                const auto id = js::get (t, "id").toString();
                auto play = std::make_unique<juce::TextButton> (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
                play->setTooltip ("Hear this take with the current settings");
                play->onClick = [this, id] { if (onPlayTake) onPlayTake (id); };
                play->setBounds (0, y, 30, 26);
                auto name = std::make_unique<juce::Label> (juce::String(), js::get (t, "name").toString() + "   " + juce::String (js::toNumber (t, "dur"), 1) + " s");
                name->setColour (juce::Label::textColourId, colours::ink);
                name->setBounds (36, y, 180, 26);
                name->setTooltip (cleanInfo ? cleanInfo (id) : juce::String());
                auto del = std::make_unique<juce::TextButton> ("x");
                del->setTooltip ("Delete this take (and its clips in the song)");
                del->onClick = [this, id]
                {
                    state.commit();
                    auto& S = state.project();
                    auto* tk = js::get (S, "takes").getArray();
                    for (int k = tk->size(); --k >= 0;)
                        if (js::get (tk->getReference (k), "id").toString() == id)
                            tk->remove (k);
                    auto* clips = js::get (S, "clips").getArray();
                    for (int k = clips->size(); --k >= 0;)
                        if (js::get (clips->getReference (k), "a").toString() == id)
                            clips->remove (k);
                    state.changed();
                    if (onToast)
                        onToast ("Take deleted", [this] { if (state.undo()) state.changed(); });
                };
                del->setBounds (220, y, 26, 26);
                for (auto* c : std::initializer_list<juce::Component*> { play.get(), name.get(), del.get() })
                    takesList.addAndMakeVisible (c);
                takeItems.push_back (std::move (play));
                takeItems.push_back (std::move (name));
                takeItems.push_back (std::move (del));
                y += 30;
            }
    takesList.setSize (250, std::max (y, 30));
    // the tab's settings
    const auto add = [this] (std::unique_ptr<juce::Component> c)
    {
        panel.addAndMakeVisible (*c);
        items.push_back (std::move (c));
    };
    const auto toggle = [&] (const juce::String& key, const juce::String& label)
    {
        auto b = std::make_unique<juce::ToggleButton> (label);
        b->setToggleState (js::truthy (getK (ch, key)), juce::dontSendNotification);
        b->onClick = [this, key, raw = b.get()] { set (key, raw->getToggleState(), false); };
        add (std::move (b));
    };
    const auto sliders = [&] (const std::vector<Def>& defs)
    {
        for (auto& d : defs)
        {
            const auto key = juce::String (d.key);
            add (std::make_unique<SliderRow> (d, js::toNumber (getK (ch, key)), [this, key] (double v) { set (key, v, true); }));
        }
    };
    if (tab == "tune")
    {
        toggle ("tune.on", "Auto-tune on");
        sliders (tuneDefs);
    }
    else if (tab == "voice")
        sliders (voiceDefs);
    else if (tab == "harm")
    {
        for (auto which : { "harm.a", "harm.b" })
        {
            auto box = std::make_unique<juce::ComboBox>();
            static const std::vector<std::pair<const char*, const char*>> opts { { "off", "Off" }, { "+3", "3rd above" }, { "+4", "4th above" }, { "+5", "5th above" },
                                                                                 { "+6", "6th above" }, { "+8", "Octave above" }, { "-3", "3rd below" }, { "-4", "4th below" },
                                                                                 { "-5", "5th below" }, { "-6", "6th below" }, { "-8", "Octave below" } };
            int id = 1;
            for (auto& [v, l] : opts)
            {
                box->addItem (juce::String (juce::String (which) == "harm.a" ? "Voice 1: " : "Voice 2: ") + l, id);
                if (getK (ch, which).toString() == juce::String (v))
                    box->setSelectedId (id, juce::dontSendNotification);
                ++id;
            }
            box->onChange = [this, key = juce::String (which), raw = box.get()] { set (key, opts[static_cast<size_t> (raw->getSelectedId() - 1)].first, false); };
            add (std::move (box));
        }
        sliders (harmDefs);
    }
    else
    {
        toggle ("clean.on", "Noise cancel on");
        sliders (cleanDefs);
    }
}

void VocalView::timerCallback()
{
    const bool r = isRecording && isRecording();
    if (rec.getButtonText() != (r ? "Stop" : "Record"))
        rec.setButtonText (r ? "Stop" : "Record");
    if (r)
        repaint();
}

void VocalView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    const auto ch = track();
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    g.drawText (js::truthy (ch) ? js::get (js::get (ch, "vox"), "preset").toString() + (status.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + status : juce::String())
                                : juce::String ("Add a vocal track, then record or import a vocal"),
                10, 44, getWidth() - 20, 18, juce::Justification::centredLeft, true);
    if (isRecording && isRecording() && inputLevel)
    {
        const float lvl = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (inputLevel(), -60.0f) + 60) / 60);
        g.setColour (colours::coral);
        g.fillRect (rec.getRight() + 6, rec.getBottom() - 6, static_cast<int> (120 * lvl), 4);
    }
    g.setColour (colours::ink);
    g.setFont (font (Face::interSemiBold, 13));
    g.drawText ("Takes", takesView.getX(), takesView.getY() - 22, 100, 20, juce::Justification::centredLeft, false);
}

void VocalView::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto top = r.removeFromTop (28);
    trackBox.setBounds (top.removeFromLeft (160));
    top.removeFromLeft (6);
    newTrack.setBounds (top.removeFromLeft (110));
    top.removeFromLeft (10);
    rec.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (140);
    import.setBounds (top.removeFromLeft (120));
    hold.setBounds (top.removeFromRight (140));
    r.removeFromTop (30);
    auto left = r.removeFromLeft (260);
    left.removeFromTop (24);
    takesView.setBounds (left);
    r.removeFromLeft (10);
    auto tabRow = r.removeFromTop (28);
    for (auto* b : tabs)
        b->setBounds (tabRow.removeFromLeft (100).reduced (1, 0));
    tabRow.removeFromLeft (14);
    prevPreset.setBounds (tabRow.removeFromLeft (26));
    presetBox.setBounds (tabRow.removeFromLeft (170).reduced (2, 0));
    nextPreset.setBounds (tabRow.removeFromLeft (26));
    r.removeFromTop (8);
    panelView.setBounds (r);
    const int W = std::max (200, r.getWidth() - 14);
    int y = 0;
    for (auto& c : items)
    {
        const int h = dynamic_cast<SliderRow*> (c.get()) != nullptr ? 38 : 30;
        c->setBounds (0, y, std::min (W, 420), h - 4);
        y += h;
    }
    panel.setSize (W, y + 10);
}
} // namespace bb::ui
