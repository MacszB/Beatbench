#include "ui/VocalView.h"
#include "ui/Guide.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/VocalPresets.h"
#include "vocals/VocalProcessor.h"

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

const char* const noteNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* const scaleNames[] { "major", "minor", "dorian", "phrygian", "mixolydian", "harmonic minor", "major pentatonic", "minor pentatonic" };

// a row of controls side by side, each its own width
class HRow final : public juce::Component
{
public:
    void add (std::unique_ptr<juce::Component> c, int width)
    {
        addAndMakeVisible (*c);
        parts.emplace_back (std::move (c), width);
    }
    void resized() override
    {
        int x = 0;
        for (auto& [c, w] : parts)
        {
            c->setBounds (x, 0, w, getHeight());
            x += w + gap;
        }
    }
    int gap = 4;
    std::vector<std::pair<std::unique_ptr<juce::Component>, int>> parts;
};

// a take's name: click to show it in the graph, right-click to rename or delete
class TakeButton final : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    std::function<void()> onMenu;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onMenu)
            return onMenu();
        juce::TextButton::mouseDown (e);
    }
};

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
// vocals.js the voice pad: pitch across (-12..12 semitones), size (formant) up and down (up smaller,
// down bigger); double-click for the original voice
class VoicePad final : public juce::Component
{
public:
    std::function<std::pair<double, double>()> values;   // pitch, formant
    std::function<void (double pitch, double formant)> onSet;
    void paint (juce::Graphics& g) override
    {
        const auto r = pad().toFloat();
        g.setColour (juce::Colour (0xff14171c));
        g.fillRoundedRectangle (r, 8);
        g.setColour (juce::Colour (0xff232832));
        g.drawVerticalLine (static_cast<int> (r.getCentreX()), r.getY() + 6, r.getBottom() - 6);
        g.drawHorizontalLine (static_cast<int> (r.getCentreY()), r.getX() + 6, r.getRight() - 6);
        g.setColour (juce::Colour (0xff2c323c));
        g.drawRoundedRectangle (r, 8, 1);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 11));
        g.drawText ("Lower", r.reduced (6).toNearestInt(), juce::Justification::centredLeft, false);
        g.drawText ("Higher", r.reduced (6).toNearestInt(), juce::Justification::centredRight, false);
        g.drawText ("Smaller", r.reduced (4).toNearestInt(), juce::Justification::centredTop, false);
        g.drawText ("Bigger", r.reduced (4).toNearestInt(), juce::Justification::centredBottom, false);
        const auto [p, f] = values ? values() : std::pair<double, double> { 0, 0 };
        const float x = r.getX() + static_cast<float> ((p + 12) / 24) * r.getWidth(), y = r.getY() + static_cast<float> ((12 - f) / 24) * r.getHeight();
        g.setColour (mint.withAlpha (.3f));
        g.fillEllipse (x - 11, y - 11, 22, 22);
        g.setColour (mint);
        g.fillEllipse (x - 6, y - 6, 12, 12);
        g.setColour (colours::ink);
        g.setFont (font (Face::interMedium, 12));
        const auto st = [] (double v) { return v == 0 ? juce::String ("0") : (v > 0 ? "+" : "") + juce::String (v, std::fmod (v, 1) != 0 ? 1 : 0) + " st"; };
        g.drawText ("Pitch " + st (p) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "Size " + st (f), pad().getRight() + 14, pad().getY(), 200, 18, juce::Justification::centredLeft, false);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 11));
        g.drawFittedText ("Drag to design the voice: left and right move the pitch, up and down the size (formant). Double-click for the original voice.",
                          pad().getRight() + 14, pad().getY() + 22, std::max (60, getWidth() - pad().getRight() - 14), 48, juce::Justification::topLeft, 3, 1.0f);
    }
    juce::Rectangle<int> pad() const { return { 0, 0, getHeight(), getHeight() }; }
    void mouseDown (const juce::MouseEvent& e) override { setFrom (e.position); }
    void mouseDrag (const juce::MouseEvent& e) override { setFrom (e.position); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (onSet)
            onSet (0, 0);
        repaint();
    }

private:
    void setFrom (juce::Point<float> m)
    {
        const auto r = pad().toFloat();
        const double x = std::clamp ((m.x - r.getX()) / r.getWidth(), 0.0f, 1.0f), y = std::clamp ((m.y - r.getY()) / r.getHeight(), 0.0f, 1.0f);
        const double pitch = std::round ((x * 2 - 1) * 12), formant = std::round ((1 - y * 2) * 24) / 2;
        if (values && values() == std::make_pair (pitch, formant))
            return;
        if (onSet)
            onSet (pitch, formant);
        repaint();
    }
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
        if (getSetting)
            model::newVocalDefaults (c, getSetting ("newVocPreset").toString(), static_cast<bool> (getSetting ("newVocClean")), getSetting ("vocPresets"));
        js::get (state.project(), "channels").getArray()->add (c);
        shown = js::get (c, "id").toString();
        state.changed();
        if (onToast)
            onToast (js::get (c, "name").toString() + " added" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "record or import a vocal", {});
    };
    micBox.setTooltip ("Where you sing: the audio device's own inputs, or another microphone on this PC (a headset). Playback stays on the audio device.");
    micBox.onChange = [this]
    {
        const int id = micBox.getSelectedId();
        if (id <= 0 || ! setSetting)
            return;
        setSetting ("recInput", id == 1 ? juce::String() : micList[id - 2]);
    };
    addAndMakeVisible (micBox);
    countIn.setTooltip ("Count in before recording: the room on its own first (it teaches noise cancel what to remove), then the song");
    monitorBtn.setTooltip ("Hear yourself while recording (use headphones so the speakers don't feed back)");
    for (auto* b : { &countIn, &monitorBtn })
    {
        b->setClickingTogglesState (true);
        b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.4f));
        addAndMakeVisible (b);
    }
    countIn.onClick = [this] { if (setSetting) setSetting ("vocCount", countIn.getToggleState()); };
    monitorBtn.onClick = [this]
    {
        if (setSetting)
            setSetting ("vocMon", monitorBtn.getToggleState());
        if (onToast)
            onToast (monitorBtn.getToggleState() ? "Monitoring on: use headphones so the speakers don't feed back" : "Monitoring off", {});
    };
    rec.setTooltip ("Record a take on this track (the song plays along after the count-in)");
    rec.onClick = [this] { if (onRecord) onRecord (js::get (track(), "id").toString()); };
    import.setTooltip ("Bring in a vocal from an audio file");
    import.onClick = [this] { if (onImport) onImport (js::get (track(), "id").toString()); };
    demo.setTooltip ("Adds a synthesized, slightly out-of-tune vocal line so you can try auto-tune and the voice changer");
    demo.onClick = [this] { if (onDemo) onDemo (js::get (track(), "id").toString()); };
    ui::guide (demo, "voc-demo");
    aiVocal.setTooltip ("Type a word or a sentence and a voice says or sings it: a new sound in My sounds");
    aiVocal.onClick = [this] { if (onAiVocal) onAiVocal(); };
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
        const auto list = presets();
        const auto cur = js::get (js::get (track(), "vox"), "preset").toString();
        int i = -1;
        for (int k = 0; k < list.size(); ++k)
            if (js::get (list[k], "name").toString() == cur)
                i = k;
        applyPreset (((i < 0 ? (d > 0 ? -1 : 0) : i) + d + list.size()) % list.size());
    };
    prevPreset.onClick = [step] { step (-1); };
    nextPreset.onClick = [step] { step (1); };
    savePreset.setTooltip ("Save this voice (tuning style, voice changer, harmonies) as a preset of your own");
    savePreset.onClick = [this]
    {
        auto ch = track();
        if (! js::truthy (ch))
            return;
        auto* w = new juce::AlertWindow ("Save the voice as a preset", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", "My voice");
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim().substring (0, 30);
            auto c = track();
            if (r != 1 || name.isEmpty() || ! js::truthy (c) || ! getSetting || ! setSetting)
                return;
            const auto mine = model::saveVocalPreset (c, name, getSetting ("vocPresets"));
            if (! mine)
            {
                if (onToast)
                    onToast ("A built-in preset has that name. Pick another.", {});
                return;
            }
            setSetting ("vocPresets", *mine);
            state.commit();
            js::set (js::get (c, "vox"), "preset", name);
            state.changed();
            builtFor = {};
            refresh();
            if (onToast)
                onToast ("Saved preset " + name, {});
        }), true);
    };
    delPreset.setTooltip ("Delete this preset of yours");
    delPreset.onClick = [this]
    {
        auto ch = track();
        if (! js::truthy (ch) || ! getSetting || ! setSetting)
            return;
        const auto name = js::get (js::get (ch, "vox"), "preset").toString();
        juce::Array<juce::var> mine;
        if (auto* m = getSetting ("vocPresets").getArray())
            for (auto& x : *m)
                if (js::get (x, "name").toString() != name)
                    mine.add (x);
        setSetting ("vocPresets", mine);
        js::set (js::get (ch, "vox"), "preset", "Custom");
        state.changed();
        refresh();
        if (onToast)
            onToast ("Preset deleted", {});
    };
    for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &prevPreset, &nextPreset, &savePreset })
        addAndMakeVisible (c);
    addChildComponent (delPreset);
    for (auto* c : std::initializer_list<juce::Component*> { &trackBox, &newTrack, &rec, &import, &demo, &aiVocal, &hold })
        addAndMakeVisible (c);
    takesView.setViewedComponent (&takesList, false);
    panelView.setViewedComponent (&panel, false);
    takesView.setScrollBarsShown (true, false);
    panelView.setScrollBarsShown (true, false);
    addAndMakeVisible (takesView);
    addAndMakeVisible (graph);
    addAndMakeVisible (panelView);
    // the guide ids (vocals.js data-g)
    ui::guide (trackBox, "voc-track");
    ui::guide (newTrack, "voc-new");
    ui::guide (rec, "voc-rec");
    ui::guide (micBox, "voc-mic");
    ui::guide (graph, "voc-graph");
    ui::guide (*tabs[0], "voc-tune voc-detect voc-notes");
    ui::guide (*tabs[1], "voc-fx voc-pad");
    ui::guide (*tabs[2], "voc-harm");
    ui::guide (*tabs[3], "voc-clean voc-noise");
    ui::guide (presetBox, "voc-preset");
    startTimerHz (15);
    refresh();
}

void VocalView::showTake (const juce::String& ch, const juce::String& take)
{
    shown = ch;
    selTake = take;
    builtFor = {};
    refresh();
}

void VocalView::showTabFor (const juce::String& g)
{
    const auto t = g == "voc-tune" || g == "voc-detect" || g == "voc-notes" ? "tune" : g == "voc-fx" || g == "voc-pad" ? "voice" : g == "voc-harm" ? "harm"
                 : g == "voc-clean" || g == "voc-noise" ? "clean" : "";
    if (juce::String (t).isNotEmpty() && tab != t)
    {
        tab = t;
        builtFor = {};
        refresh();
    }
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
    if (! key.startsWith ("clean") && key != "tune.key" && key != "tune.scale" && key != "tune.notes" && key != "fx.on")
        js::set (js::get (ch, "vox"), "preset", "Custom");
    state.changed();
}

void VocalView::fillMics()
{
    if (! micChoices)
        return;
    auto [dev, names] = micChoices();
    micList = names;
    micBox.clear (juce::dontSendNotification);
    micBox.addItem ("Mic: " + dev + " inputs", 1);
    for (int i = 0; i < names.size(); ++i)
        micBox.addItem ("Mic: " + names[i], i + 2);
    const auto cur = getSetting ? getSetting ("recInput").toString() : juce::String();
    if (cur.isEmpty())
        micBox.setSelectedId (1, juce::dontSendNotification);
    else if (names.contains (cur))
        micBox.setSelectedId (names.indexOf (cur) + 2, juce::dontSendNotification);
    else
        micBox.setText ("Mic: " + cur + " (not connected)", juce::dontSendNotification);
}

void VocalView::later (std::function<void()> f)
{
    juce::Component::SafePointer<VocalView> self (this);
    juce::MessageManager::callAsync ([self, f] { if (self != nullptr) f(); });
}

void VocalView::deleteTake (const juce::String& id)
{
    state.commit();
    auto& S = state.project();
    if (auto* tk = js::get (S, "takes").getArray())
        for (int k = tk->size(); --k >= 0;)
            if (js::get (tk->getReference (k), "id").toString() == id)
                tk->remove (k);
    if (auto* clips = js::get (S, "clips").getArray())
        for (int k = clips->size(); --k >= 0;)
            if (js::get (clips->getReference (k), "a").toString() == id)
                clips->remove (k);
    state.changed();
    if (onToast)
        onToast ("Take deleted", [this] { if (state.undo()) state.changed(); });
}

juce::Array<juce::var> VocalView::presets() const { return model::allVocalPresets (getSetting ? getSetting ("vocPresets") : juce::var()); }

void VocalView::applyPreset (int index)
{
    auto ch = track();
    const auto list = presets();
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

void VocalView::detectKey()
{
    // vocals.js detectKey: from the notes this track's takes spend their time on
    auto ch = track();
    const auto& S = state.project();
    std::vector<std::pair<std::vector<float>, std::vector<float>>> ans;
    int takes = 0;
    if (auto* tk = js::get (S, "takes").getArray())
        for (auto& t : *tk)
            if (js::get (t, "ch").toString() == js::get (ch, "id").toString())
            {
                ++takes;
                if (const auto i = vocals::VocalProcessor::shared().info (js::get (t, "id").toString()))
                    ans.emplace_back (i->pitch.f0, i->pitch.conf);
            }
    const auto toast = [this] (const juce::String& m) { if (onToast) onToast (m, {}); };
    if (takes == 0)
        return toast ("Record or import a take first, then Detect finds its key.");
    std::optional<dsp::vdsp::Key> prefer;
    const auto songScale = js::get (S, "scale").toString();
    const int songKey = static_cast<int> (js::toNumber (js::get (S, "key"))) % 12;
    if (songScale == "major" || songScale == "minor")
        prefer = dsp::vdsp::Key { songKey, songScale == "minor", 0 };
    const auto r = ans.empty() ? std::nullopt : dsp::vdsp::detectKey (ans, prefer);
    if (! r)
        return toast (status.isNotEmpty() ? "Still listening to the take. Try Detect again in a moment." : "Not enough sung notes to tell the key yet.");
    state.commit();
    auto tune = js::get (js::get (ch, "vox"), "tune");
    js::set (tune, "key", r->key);
    js::set (tune, "scale", r->minor ? "minor" : "major");
    state.changed();
    const auto found = juce::String (noteNames[r->key]) + (r->minor ? " minor" : " major");
    const auto song = songScale.isNotEmpty() && songScale != "off" ? juce::String (noteNames[songKey]) + " " + songScale : juce::String();
    toast ("Sounds like " + found + (song.isNotEmpty() && song != found ? " (the song is set to " + song + ")" : juce::String()) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "auto-tune uses it now");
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
    if (micBox.getNumItems() == 0)
        fillMics();
    micBox.setEnabled (! (isRecording && isRecording()));
    if (getSetting)
    {
        countIn.setToggleState (! getSetting ("vocCount").isBool() || static_cast<bool> (getSetting ("vocCount")), juce::dontSendNotification);
        monitorBtn.setToggleState (static_cast<bool> (getSetting ("vocMon")), juce::dontSendNotification);
    }
    presetBox.clear (juce::dontSendNotification);
    {
        const auto list = presets();
        const auto cur = js::get (js::get (ch, "vox"), "preset").toString();
        juce::String cat;
        bool mineNow = false;
        for (int k = model::vocalPresets().size(); k < list.size(); ++k)
            mineNow = mineNow || js::get (list[k], "name").toString() == cur;
        delPreset.setVisible (js::truthy (ch) && mineNow);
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
        for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &prevPreset, &nextPreset, &savePreset })
            c->setEnabled (js::truthy (ch));
    }
    for (int t = 0; t < tabs.size(); ++t)
        tabs[t]->setToggleState ((t == 0 && tab == "tune") || (t == 1 && tab == "voice") || (t == 2 && tab == "harm") || (t == 3 && tab == "clean"), juce::dontSendNotification);
    // rebuilt when the track, tab or takes change shape (not while a slider is dragged)
    juce::String key = js::get (ch, "id").toString() + tab + juce::JSON::toString (js::get (state.project(), "takes"), true)
                     + js::get (js::get (js::get (ch, "vox"), "tune"), "on").toString() + js::get (js::get (js::get (ch, "vox"), "clean"), "on").toString()
                     + js::get (js::get (js::get (ch, "vox"), "harm"), "a").toString() + js::get (js::get (js::get (ch, "vox"), "harm"), "b").toString()
                     + js::get (js::get (js::get (ch, "vox"), "tune"), "key").toString() + js::get (js::get (js::get (ch, "vox"), "tune"), "scale").toString()
                     + js::get (js::get (js::get (ch, "vox"), "tune"), "notes").toString() + js::get (state.project(), "key").toString() + js::get (state.project(), "scale").toString();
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
    {
        graph.setTake ({});
        return;
    }
    // the takes; the one shown in the graph (the newest, until you pick one)
    int y = 0;
    {
        juce::String last;
        bool found = false;
        if (auto* takes = js::get (state.project(), "takes").getArray())
            for (auto& t : *takes)
                if (js::get (t, "ch").toString() == js::get (ch, "id").toString())
                {
                    last = js::get (t, "id").toString();
                    found = found || last == selTake;
                }
        if (! found)
            selTake = last;
        graph.setTake (selTake);
    }
    if (auto* takes = js::get (state.project(), "takes").getArray())
        for (auto& t : *takes)
            if (js::get (t, "ch").toString() == js::get (ch, "id").toString())
            {
                const auto id = js::get (t, "id").toString();
                auto play = std::make_unique<juce::TextButton> (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")));
                play->setTooltip ("Hear this take with the current settings");
                play->setComponentID ("take-play");
                play->getProperties().set ("take", id);
                play->onClick = [this, id] { if (onPlayTake) onPlayTake (id); };
                play->setBounds (0, y, 30, 26);
                auto name = std::make_unique<TakeButton> (js::get (t, "name").toString() + "   " + juce::String (js::toNumber (t, "dur"), 1) + " s");
                name->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.35f));
                name->setToggleState (id == selTake, juce::dontSendNotification);
                name->onClick = [this, id] { later ([this, id] { selTake = id; builtFor = {}; refresh(); }); };
                name->setTooltip ("Click to see this take in the graph; right-click to rename it");
                name->onMenu = [this, id]
                {
                    juce::PopupMenu m;
                    m.addItem (1, "Rename...");
                    m.addItem (2, "Delete");
                    m.showMenuAsync ({}, [this, id] (int r)
                    {
                        if (r == 2)
                            return deleteTake (id);
                        if (r != 1)
                            return;
                        auto* w = new juce::AlertWindow ("Rename take", {}, juce::MessageBoxIconType::NoIcon);
                        w->addTextEditor ("name", js::get (model::take (state.project(), id), "name").toString());
                        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
                        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, id, w] (int ok)
                        {
                            const auto nm = w->getTextEditorContents ("name").trim().substring (0, 40);
                            if (ok == 1 && nm.isNotEmpty())
                            {
                                state.commit();
                                js::set (model::take (state.project(), id), "name", nm);
                                state.changed();
                            }
                        }), true);
                    });
                };
                name->setBounds (36, y, 180, 26);
                name->setTooltip (cleanInfo ? cleanInfo (id) : juce::String());
                auto del = std::make_unique<juce::TextButton> ("x");
                del->getProperties().set ("take", id);
                del->setComponentID ("take-del");
                del->setTooltip ("Delete this take (and its clips in the song)");
                // the list is rebuilt by what this does, so it runs after the click (the button goes with the list)
                del->onClick = [this, id] { later ([this, id] { deleteTake (id); }); };
                del->setBounds (220, y, 26, 26);
                for (auto* c : std::initializer_list<juce::Component*> { play.get(), name.get(), del.get() })
                    takesList.addAndMakeVisible (c);
                takeItems.push_back (std::move (play));
                takeItems.push_back (std::move (name));
                takeItems.push_back (std::move (del));
                y += 30;
            }
    takesList.setSize (250, std::max (y, 30));
    updateTakeButtons();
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
        const auto& S = state.project();
        const auto t = js::get (js::get (ch, "vox"), "tune");
        auto row = std::make_unique<HRow>();
        auto key = std::make_unique<juce::ComboBox>();
        key->addItem ("Song key (" + juce::String (noteNames[static_cast<int> (js::toNumber (js::get (S, "key"))) % 12]) + ")", 100);
        for (int i = 0; i < 12; ++i)
            key->addItem (noteNames[i], i + 1);
        key->setSelectedId (js::get (t, "key").toString() == "auto" || js::isNullish (js::get (t, "key")) ? 100 : static_cast<int> (js::toNumber (js::get (t, "key"))) + 1, juce::dontSendNotification);
        key->onChange = [this, raw = key.get()] { set ("tune.key", raw->getSelectedId() == 100 ? juce::var ("auto") : juce::var (raw->getSelectedId() - 1), false); };
        key->setTooltip ("The key auto-tune tunes to");
        auto detect = std::make_unique<juce::TextButton> ("Detect");
        detect->setTooltip ("Listens to this track's takes and sets the key and scale they're sung in");
        detect->onClick = [this] { detectKey(); };
        auto scale = std::make_unique<juce::ComboBox>();
        const auto songScale = js::get (S, "scale").toString();
        scale->addItem ("Song scale (" + (songScale.isEmpty() || songScale == "off" ? juce::String ("chromatic") : songScale) + ")", 100);
        scale->addItem ("Chromatic (every note)", 101);
        for (int i = 0; i < 8; ++i)
            scale->addItem (juce::String (scaleNames[i]).substring (0, 1).toUpperCase() + juce::String (scaleNames[i]).substring (1), i + 1);
        const auto cur = js::get (t, "scale").toString();
        if (cur == "custom")
        {
            scale->addItem ("Your notes", 102);
            scale->setSelectedId (102, juce::dontSendNotification);
        }
        else
        {
            scale->setSelectedId (cur == "off" ? 101 : 100, juce::dontSendNotification);
            for (int i = 0; i < 8; ++i)
                if (cur == scaleNames[i])
                    scale->setSelectedId (i + 1, juce::dontSendNotification);
        }
        scale->onChange = [this, raw = scale.get()]
        {
            const int id = raw->getSelectedId();
            if (id != 102)
                set ("tune.scale", id == 100 ? juce::String ("auto") : id == 101 ? juce::String ("off") : juce::String (scaleNames[id - 1]), false);
        };
        row->add (std::move (key), 140);
        row->add (std::move (detect), 70);
        row->add (std::move (scale), 190);
        add (std::move (row));
        // the notes auto-tune can land on: click one to take it out or put it back
        auto notes = std::make_unique<HRow>();
        notes->gap = 1; // twelve buttons wide enough for "C#" in the panel's 420 px
        const auto mask = vocals::maskOf (S, ch);
        for (int i = 0; i < 12; ++i)
        {
            auto b = std::make_unique<juce::TextButton> (noteNames[i]);
            b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.45f));
            b->setToggleState (mask[static_cast<size_t> (i)], juce::dontSendNotification);
            b->setTooltip ("The notes auto-tune can land on. Click a note to take it out or put it back.");
            b->onClick = [this, i, mask]
            {
                auto m = mask;
                m[static_cast<size_t> (i)] = ! m[static_cast<size_t> (i)];
                if (std::none_of (m.begin(), m.end(), [] (bool v) { return v; }))
                {
                    if (onToast)
                        onToast ("Keep at least one note.", {});
                    return;
                }
                juce::String s;
                for (auto v : m)
                    s << (v ? "1" : "0");
                state.commit();
                auto tune = js::get (js::get (track(), "vox"), "tune");
                js::set (tune, "scale", "custom");
                js::set (tune, "notes", s);
                state.changed();
            };
            notes->add (std::move (b), 34);
        }
        add (std::move (notes));
        sliders (tuneDefs);
    }
    else if (tab == "voice")
    {
        {
            // the voice changer's switch: its effects act only while it is on (a preset that changes the voice turns it on)
            auto b = std::make_unique<juce::ToggleButton> ("Voice changer on");
            b->setToggleState (model::voiceChangerOn (js::get (ch, "vox")), juce::dontSendNotification);
            b->setTooltip ("The pitch, size and voice effects below act only while this is on. The compressor, de-esser, tone and air always do.");
            b->onClick = [this, raw = b.get()] { set ("fx.on", raw->getToggleState(), false); };
            add (std::move (b));
        }
        auto pad = std::make_unique<VoicePad>();
        auto* padRaw = pad.get();
        pad->values = [this]
        {
            const auto fx = js::get (js::get (track(), "vox"), "fx");
            return std::make_pair (js::toNumber (js::get (fx, "pitch")), js::toNumber (js::get (fx, "formant")));
        };
        add (std::move (pad));
        const auto first = items.size();
        sliders (voiceDefs);
        SliderRow *pitchRow = nullptr, *formRow = nullptr;
        for (auto k = first; k < items.size(); ++k)
            if (auto* row = dynamic_cast<SliderRow*> (items[k].get()))
            {
                if (juce::String (row->def.key) == "fx.pitch")
                    pitchRow = row;
                else if (juce::String (row->def.key) == "fx.formant")
                    formRow = row;
            }
        // the pad moves both sliders, and they move the dot
        padRaw->onSet = [this, pitchRow, formRow] (double p, double f)
        {
            set ("fx.pitch", p, true);
            set ("fx.formant", f, true);
            for (auto [row, v] : { std::pair<SliderRow*, double> { pitchRow, p }, { formRow, f } })
                if (row != nullptr)
                {
                    row->s.setValue (v, juce::dontSendNotification);
                    row->repaint();
                }
        };
        for (auto* row : { pitchRow, formRow })
            if (row != nullptr)
            {
                const auto key = juce::String (row->def.key);
                row->onSet = [this, key, padRaw] (double v)
                {
                    set (key, v, true);
                    padRaw->repaint();
                };
            }
    }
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
        // quick picks (vocals.js HQUICK)
        auto quick = std::make_unique<HRow>();
        static const std::vector<std::array<const char*, 3>> hq { { "Off", "off", "off" }, { "3rd above", "+3", "off" }, { "3rd + 5th", "+3", "+5" },
                                                                  { "3rd below", "-3", "off" }, { "Octaves", "+8", "-8" }, { "Triad", "+3", "-4" } };
        for (auto& q : hq)
        {
            auto b = std::make_unique<juce::TextButton> (q[0]);
            b->setColour (juce::TextButton::buttonOnColourId, mint.withAlpha (.45f));
            b->setToggleState (getK (ch, "harm.a").toString() == juce::String (q[1]) && getK (ch, "harm.b").toString() == juce::String (q[2]), juce::dontSendNotification);
            b->onClick = [this, a = juce::String (q[1]), bb = juce::String (q[2])]
            {
                state.commit();
                auto vox = js::get (track(), "vox");
                js::set (js::get (vox, "harm"), "a", a);
                js::set (js::get (vox, "harm"), "b", bb);
                js::set (vox, "preset", "Custom");
                state.changed();
            };
            quick->add (std::move (b), 74);
        }
        items.insert (items.begin(), std::move (quick));
        panel.addAndMakeVisible (*items.front());
        sliders (harmDefs);
    }
    else
    {
        toggle ("clean.on", "Noise cancel on");
        sliders (cleanDefs);
    }
}

void VocalView::updateTakeButtons()
{
    for (auto& c : takeItems)
        if (c->getComponentID() == "take-play")
            if (auto* b = dynamic_cast<juce::TextButton*> (c.get()))
            {
                const bool on = isTakePlaying && isTakePlaying (b->getProperties()["take"].toString());
                const auto text = juce::String (juce::CharPointer_UTF8 (on ? "\xe2\x96\xa0" : "\xe2\x96\xb6")); // stop square or play triangle
                if (b->getButtonText() != text)
                {
                    b->setButtonText (text);
                    b->setTooltip (on ? "Stop playing this take" : "Hear this take with the current settings");
                }
            }
}

void VocalView::timerCallback()
{
    if (! isShowing())
        return; // (closed: no input meter to draw, no inputs to list)
    updateTakeButtons(); // (a take that finished playing shows Play again)
    // the Windows inputs again now and then: a headset may be plugged in while the window is open
    if (++micTick % 45 == 0 && ! micBox.isPopupActive())
        fillMics();
    const bool r = isRecording && isRecording();
    if (rec.getButtonText() != (r ? "Stop" : "Record"))
        rec.setButtonText (r ? "Stop" : "Record");
    // the input meter, always: you can see the mic working before you record
    const float lvl = inputLevel ? inputLevel() : 0.0f;
    const float was = meter;
    meter = std::max (lvl, meter * .8f);
    if (std::abs (meter - was) > 1e-5f || r)
        repaint (rec.getX(), rec.getBottom(), monitorBtn.getRight() - rec.getX(), 14);
}

void VocalView::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg1);
    // the tab's settings and the takes on cards, as in Settings
    if (! panelView.getBounds().isEmpty())
        drawCard (g, panelView.getBounds().expanded (8, 6));
    if (! takesView.getBounds().isEmpty())
        drawCard (g, takesView.getBounds().expanded (6, 6));
    const auto ch = track();
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    if (const auto mp = micProblem ? micProblem() : juce::String(); mp.isNotEmpty())
    {
        g.setColour (colours::coral);
        g.drawText ("Mic: " + mp, 10, 44, micBox.getX() - 20, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
    }
    else
    g.drawText (js::truthy (ch) ? js::get (js::get (ch, "vox"), "preset").toString() + (status.isNotEmpty() ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + status : juce::String())
                                : juce::String ("Add a vocal track, then record or import a vocal"),
                10, 44, getWidth() - 20, 18, juce::Justification::centredLeft, true);
    if (inputLevel)
    {
        // the input level over -60 dB .. 0 dB; red when it is near clipping
        const float db = juce::Decibels::gainToDecibels (meter, -60.0f), lvl = juce::jlimit (0.0f, 1.0f, (db + 60) / 60);
        const int w = monitorBtn.getRight() - rec.getX();
        g.setColour (colours::bg3);
        g.fillRect (rec.getX(), rec.getBottom() + 3, w, 4);
        g.setColour (db > -3 ? colours::coral : isRecording && isRecording() ? mint : mint.withAlpha (.6f));
        g.fillRect (rec.getX(), rec.getBottom() + 3, static_cast<int> (static_cast<float> (w) * lvl), 4);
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
    top.removeFromLeft (4);
    countIn.setBounds (top.removeFromLeft (76));
    top.removeFromLeft (4);
    monitorBtn.setBounds (top.removeFromLeft (72));
    top.removeFromLeft (10);
    import.setBounds (top.removeFromLeft (120));
    top.removeFromLeft (4);
    demo.setBounds (top.removeFromLeft (100));
    hold.setBounds (top.removeFromRight (140));
    micBox.setBounds (r.getRight() - 300, r.getY() + 4, 300, 24);
    r.removeFromTop (30);
    graph.setBounds (r.removeFromBottom (std::max (160, r.getHeight() * 2 / 5)));
    r.removeFromBottom (8);
    auto left = r.removeFromLeft (260);
    aiVocal.setBounds (left.removeFromTop (24).removeFromRight (110).withTrimmedBottom (2)); // (next to "Takes")
    takesView.setBounds (left);
    r.removeFromLeft (10);
    auto tabRow = r.removeFromTop (28);
    for (auto* b : tabs) // each as wide as its words ("Noise cancel" was cut short)
    {
        const auto f = getLookAndFeel().getTextButtonFont (*b, tabRow.getHeight());
        const int w = std::max (76, static_cast<int> (juce::GlyphArrangement::getStringWidth (f, b->getButtonText())) + 26);
        b->setBounds (tabRow.removeFromLeft (w).reduced (1, 0));
    }
    tabRow.removeFromLeft (12);
    prevPreset.setBounds (tabRow.removeFromLeft (26));
    presetBox.setBounds (tabRow.removeFromLeft (150).reduced (2, 0));
    nextPreset.setBounds (tabRow.removeFromLeft (26));
    tabRow.removeFromLeft (6);
    savePreset.setBounds (tabRow.removeFromLeft (50));
    tabRow.removeFromLeft (4);
    delPreset.setBounds (tabRow.removeFromLeft (56));
    r.removeFromTop (8);
    panelView.setBounds (r);
    const int W = std::max (200, r.getWidth() - 14);
    int y = 0;
    for (auto& c : items)
    {
        const int h = dynamic_cast<SliderRow*> (c.get()) != nullptr ? 38 : dynamic_cast<VoicePad*> (c.get()) != nullptr ? 156 : 30;
        c->setBounds (0, y, std::min (W, 420), h - 4);
        y += h;
    }
    panel.setSize (W, y + 10);
}
} // namespace bb::ui
