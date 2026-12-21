#include "ui/MidiImportDialog.h"

#include "model/JsValue.h"
#include "model/Project.h"

namespace bb::ui
{
namespace
{
const juce::Colour tcol[] = { juce::Colour (0xff7fd8ff), juce::Colour (0xffffb547), juce::Colour (0xffb79bff), juce::Colour (0xff5fe3a1),
                              juce::Colour (0xffff8f7e), juce::Colour (0xffeadf6a), juce::Colour (0xff6fa4ff), juce::Colour (0xffff86cf) };
juce::String noteName (int n)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1);
}
const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
} // namespace

// One part: its tick, name and facts, a picture of its notes, and what it becomes.
class MidiImportDialog::Row final : public juce::Component
{
public:
    Row (MidiImportDialog& o, size_t index) : owner (o), i (index)
    {
        auto& pt = owner.parts[i];
        useBox.setToggleState (pt.use, juce::dontSendNotification);
        useBox.setTooltip ("Import " + pt.label);
        useBox.onClick = [this]
        {
            owner.parts[i].use = useBox.getToggleState();
            repaint();
            owner.what();
        };
        addAndMakeVisible (useBox);
        if (! owner.channelMode)
        {
            int id = 1;
            for (auto& [v, l] : midi::destOptions (pt, owner.S))
            {
                dest.addItem (l, id);
                values.add (v);
                if (v == pt.dest)
                    dest.setSelectedId (id, juce::dontSendNotification);
                ++id;
            }
            if (! values.contains (pt.dest))
            {
                dest.addItem (pt.dest, id);
                values.add (pt.dest);
                dest.setSelectedId (id, juce::dontSendNotification);
            }
            dest.setTooltip ("What " + pt.label + " becomes");
            dest.onChange = [this]
            {
                owner.parts[i].dest = values[dest.getSelectedId() - 1];
                repaint();
                owner.what();
            };
            addAndMakeVisible (dest);
        }
        play.setTooltip ("Hear the first four bars of this part with the sound it would get");
        play.onClick = [this] { owner.listen (i); };
        addAndMakeVisible (play);
    }
    void showPlaying (bool on)
    {
        play.setButtonText (on ? juce::String::fromUTF8 ("\xe2\x96\xa0") : juce::String::fromUTF8 ("\xe2\x96\xb6"));
        play.setToggleState (on, juce::dontSendNotification);
    }
    double head = -1; // the preview's playhead (ticks), or -1
    void paint (juce::Graphics& g) override
    {
        const auto& pt = owner.parts[i];
        const auto c = tcol[i % 8];
        g.setColour (juce::Colour (0xff20242c).withAlpha (pt.use ? 1.0f : .5f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0, 2), 7);
        g.setColour (c);
        g.fillRoundedRectangle (3.0f, 6.0f, 3.0f, static_cast<float> (getHeight() - 12), 1.5f);
        g.setColour (colours::ink.withAlpha (pt.use ? 1.0f : .5f));
        g.setFont (font (Face::interSemiBold, 13));
        g.drawText (pt.label, 40, 8, 190, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (font (Face::interRegular, 12));
        g.drawText (pt.inst + dot + "ch " + juce::String (pt.ch + 1) + dot + juce::String (pt.notes.size()) + (pt.notes.size() == 1 ? " note" : " notes")
                        + (pt.drum ? juce::String() : dot + noteName (pt.lo) + "-" + noteName (pt.hi)),
                    40, 26, 200, 16, juce::Justification::centredLeft, true);
        // the notes over the whole file
        const auto lane = laneBounds().toFloat();
        g.setColour (juce::Colour (0xff15181d));
        g.fillRoundedRectangle (lane, 4);
        const double T = std::max (1.0, owner.m.lenT);
        const int span = std::max (1, pt.hi - pt.lo);
        g.setColour (c.withAlpha (pt.use ? .9f : .4f));
        for (auto& n : pt.notes)
        {
            const float x = lane.getX() + static_cast<float> (n.t0 / T) * lane.getWidth();
            const float w = std::max (1.0f, static_cast<float> ((n.t1 - n.t0) / T) * lane.getWidth());
            const float y = lane.getBottom() - 3 - static_cast<float> (n.key - pt.lo) / span * (lane.getHeight() - 7);
            g.fillRect (x, y - 1, w, 2.0f);
        }
        if (head >= 0)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (lane.getX() + static_cast<float> (head / T) * lane.getWidth(), lane.getY(), 1.5f, lane.getHeight());
        }
        if (! owner.channelMode)
        {
            g.setColour (colours::dim);
            g.setFont (font (Face::interRegular, 11));
            g.drawText (midi::destLabel (pt, pt.dest, owner.S), dest.getX(), dest.getBottom() + 1, dest.getWidth(), 14, juce::Justification::centredLeft, true);
        }
    }
    juce::Rectangle<int> laneBounds() const
    {
        const int right = owner.channelMode ? getWidth() - 10 : getWidth() - 250;
        return { 284, 9, std::max (40, right - 284), getHeight() - 18 };
    }
    void resized() override
    {
        useBox.setBounds (12, (getHeight() - 22) / 2, 24, 22);
        play.setBounds (248, (getHeight() - 28) / 2, 28, 28);
        if (! owner.channelMode)
            dest.setBounds (getWidth() - 240, 8, 230, 24);
    }
    MidiImportDialog& owner;
    size_t i;
    juce::ToggleButton useBox;
    juce::ComboBox dest;
    juce::StringArray values;
    juce::TextButton play { juce::String::fromUTF8 ("\xe2\x96\xb6") };
};

MidiImportDialog::MidiImportDialog()
{
    setWantsKeyboardFocus (true);
    partsView.setViewedComponent (&partsList, false);
    partsView.setScrollBarsShown (true, false);
    addAndMakeVisible (partsView);
    quant.addItemList ({ "Off: keep the feel", "1/32 notes", "1/16 notes", "1/8 notes", "1/4 notes" }, 1);
    quant.setTooltip ("Snap the notes to the grid, or keep them exactly where the file has them");
    group.addItemList ({ "Every part in one", "One for each part" }, 1);
    group.setTooltip ("All the parts in the same pattern (like one loop), or a pattern for each part, to arrange them on their own rows");
    len.addItemList ({ "Auto", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" }, 1);
    len.setTooltip ("How long each pattern is. Longer files are cut into sections of this length, and sections that repeat share one pattern.");
    trim.setTooltip ("Files often start with an empty bar or two. Skipping them starts the pattern on the first note's bar.");
    for (auto* c : std::initializer_list<juce::Component*> { &useTempo, &useKey, &place, &trim, &replace, &quant, &group, &len, &go, &cancel })
        addAndMakeVisible (c);
    for (auto* b : { &useTempo, &useKey, &place, &trim, &replace })
        b->onClick = [this] { what(); };
    for (auto* c : { &quant, &group, &len })
        c->onChange = [this] { what(); };
    go.onClick = [this]
    {
        stopListening();
        if (onImport)
            onImport (m, parts, options());
    };
    cancel.onClick = [this] { if (onClose) onClose(); };
}

MidiImportDialog::~MidiImportDialog() { stopTimer(); }

void MidiImportDialog::listen (size_t i)
{
    // one at a time: the same button again stops it
    const int was = playing;
    stopListening();
    if (was == static_cast<int> (i) || i >= parts.size())
        return;
    auto pt = parts[i];
    if (channelMode)
        pt.dest = "roll";
    const auto v = midi::voicesOf (pt, m, S, ch);
    if (v.voices.empty())
    {
        if (onToast)
            onToast (channelMode || pt.dest.startsWith ("ch:") ? "That channel plays a sample, which can't be heard here: import it and play the pattern"
                                                               : "Nothing to hear in this part");
        return;
    }
    playing = static_cast<int> (i);
    started = false;
    playInfo = v;
    rows[i]->showPlaying (true);
    if (onListen)
        onListen (i, v);
}

void MidiImportDialog::listening (size_t i)
{
    if (playing != static_cast<int> (i))
        return;
    started = true;
    playStart = juce::Time::getMillisecondCounterHiRes() / 1000 + .06;
    startTimerHz (30);
}

void MidiImportDialog::stopListening()
{
    if (playing < 0)
        return;
    stopTimer();
    if (onStopListen)
        onStopListen();
    if (static_cast<size_t> (playing) < rows.size())
    {
        rows[static_cast<size_t> (playing)]->showPlaying (false);
        rows[static_cast<size_t> (playing)]->head = -1;
        rows[static_cast<size_t> (playing)]->repaint();
    }
    playing = -1;
}

void MidiImportDialog::timerCallback()
{
    if (playing < 0 || ! started || static_cast<size_t> (playing) >= rows.size())
        return;
    const double el = juce::Time::getMillisecondCounterHiRes() / 1000 - playStart;
    if (el > playInfo.secs + .3)
    {
        stopListening();
        return;
    }
    // midi.js startPlay: the head at (elapsed / step + first bar) steps, in ticks
    const double bpm = js::toNumber (S, "bpm");
    const double stepT = m.ppq > 0 ? m.ppq / 4.0 : m.tps / ((m.tempo.value_or (bpm > 0 ? bpm : 120)) / 60 * 4);
    auto& r = *rows[static_cast<size_t> (playing)];
    r.head = std::max (0.0, el / playInfo.sec + playInfo.first) * stepT;
    r.repaint (r.laneBounds());
}

void MidiImportDialog::open (const midi::File& midiFile, const juce::String& fileName, const juce::var& project, bool chMode, const juce::String& channel,
                             std::optional<std::pair<double, int>> dropAt)
{
    m = midiFile;
    S = project;
    this->file = fileName;
    channelMode = chMode;
    ch = channel;
    at = dropAt;
    const double bpm = js::toNumber (S, "bpm");
    parts = midi::partsOf (m, bpm);
    for (auto& pt : parts)
    {
        pt.use = true;
        pt.dest = midi::guess (pt);
    }
    // into one channel: the drum parts for a drum channel, the rest for anything else (when the file has both)
    if (channelMode)
    {
        const auto c = model::chan (S, ch);
        const auto* s = model::SoundCatalog::builtIn().find (js::get (c, "type").toString());
        static const juce::StringArray drums { "Kicks", "Snares", "Claps", "Rims & Snaps", "Hats", "Open Hats", "Cymbals", "Toms", "Percussion" };
        const bool dr = s != nullptr && drums.contains (s->cat);
        int want = 0;
        for (auto& pt : parts)
            want += pt.drum == dr ? 1 : 0;
        if (want > 0 && want < static_cast<int> (parts.size()))
            for (auto& pt : parts)
                pt.use = pt.drum == dr;
    }
    const int bars = midi::barsOf (m, bpm);
    const bool longFile = bars > 16;
    title = channelMode ? "Import MIDI notes into " + js::get (model::chan (S, ch), "name").toString() : juce::String ("Import MIDI");
    juce::StringArray f { juce::String (parts.size()) + (parts.size() == 1 ? " part" : " parts"), juce::String (bars) + (bars == 1 ? " bar" : " bars") };
    if (m.tempo)
        f.add (juce::String (*m.tempo, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM");
    if (m.sig)
        f.add (juce::String (m.sig->first) + "/" + juce::String (m.sig->second));
    if (m.key)
        f.add (midi::keyName (*m.key));
    f.add (juce::String (m.notes.size()) + " notes");
    facts = f.joinIntoString (dot) + (m.sig && (m.sig->first != 4 || m.sig->second != 4) ? dot + "bars here are 4/4, so the patterns count 16 steps a bar" : juce::String());
    // the options (optsHTML)
    useTempo.setButtonText (m.tempo ? "Use its tempo (" + juce::String (*m.tempo, 1) + " BPM" + (m.tempoN > 1 ? ", the first of " + juce::String (m.tempoN) : juce::String()) + ")" : juce::String());
    useTempo.setToggleState (m.tempo.has_value() && ! channelMode, juce::dontSendNotification);
    useTempo.setVisible (m.tempo.has_value());
    useKey.setButtonText (m.key ? "Use its key (" + midi::keyName (*m.key) + ")" : juce::String());
    useKey.setToggleState (m.key.has_value(), juce::dontSendNotification);
    useKey.setVisible (m.key.has_value() && ! channelMode);
    quant.setSelectedId (1, juce::dontSendNotification);
    group.setSelectedId (longFile ? 2 : 1, juce::dontSendNotification);
    group.setVisible (! channelMode);
    len.setSelectedId (1, juce::dontSendNotification);
    len.setVisible (! channelMode);
    place.setButtonText (at ? "Arrange it in the playlist at bar " + juce::String (static_cast<int> (at->first / 16) + 1) : juce::String ("Arrange it in the playlist"));
    place.setToggleState (longFile || at.has_value(), juce::dontSendNotification);
    place.setVisible (! channelMode);
    trim.setToggleState (true, juce::dontSendNotification);
    replace.setButtonText ("Replace " + js::get (model::chan (S, ch), "name").toString() + "'s notes in " + js::get (model::curPat (S), "name").toString());
    replace.setToggleState (true, juce::dontSendNotification);
    replace.setVisible (channelMode);
    stopListening();
    rows.clear();
    partsList.removeAllChildren();
    for (size_t i = 0; i < parts.size(); ++i)
    {
        rows.push_back (std::make_unique<Row> (*this, i));
        partsList.addAndMakeVisible (*rows.back());
    }
    what();
    resized();
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

midi::Options MidiImportDialog::options() const
{
    midi::Options o;
    static const double qs[] = { 0, .5, 1, 2, 4 };
    static const double ls[] = { 0, 16, 32, 64, 128, 256 };
    o.mode = channelMode ? "channel" : "project";
    o.ch = ch;
    o.name = file;
    o.at = at;
    o.tempo = useTempo.isVisible() && useTempo.getToggleState();
    o.key = useKey.isVisible() && useKey.getToggleState();
    o.quant = qs[std::max (0, quant.getSelectedId() - 1)];
    o.group = group.getSelectedId() == 2 ? "parts" : "together";
    o.len = ls[std::max (0, len.getSelectedId() - 1)];
    o.place = ! channelMode && place.getToggleState();
    o.trim = trim.getToggleState();
    o.replace = channelMode && replace.getToggleState();
    return o;
}

void MidiImportDialog::what()
{
    // what pressing Import will do, said plainly (midi.js what)
    int n = 0, notes = 0;
    for (auto& pt : parts)
        if (pt.use)
        {
            ++n;
            notes += static_cast<int> (pt.notes.size());
        }
    go.setEnabled (n > 0);
    if (n == 0)
        whatText = "Pick at least one part";
    else if (channelMode)
        whatText = juce::String (notes) + (notes == 1 ? " note" : " notes") + " into " + js::get (model::chan (S, ch), "name").toString() + " in "
                 + js::get (model::curPat (S), "name").toString() + dot + "Ctrl+Z takes it back";
    else
    {
        // a dry run on a copy says exactly what it would add
        auto copy = js::deepCopy (S);
        const auto r = midi::import (copy, m, parts, options());
        if (r.err.isNotEmpty())
            whatText = r.err;
        else
        {
            const auto bars = juce::String (r.len / 16) + (r.len == 16 ? " bar" : " bars");
            const bool per = options().group == "parts";
            const auto pats = r.sections > 1 ? juce::String (per ? "patterns for each part" : "patterns") + " in " + juce::String (r.sections) + " sections of " + bars + " (repeats share one)"
                                             : juce::String (per ? "a pattern for each part" : "a pattern") + " " + bars + " long";
            whatText = "Adds " + (r.channels > 0 ? juce::String (r.channels) + (r.channels == 1 ? " channel and " : " channels and ") : juce::String()) + pats
                     + (r.placed ? ", arranged in the playlist" : "") + dot + "Ctrl+Z takes it back";
        }
    }
    repaint();
}

juce::Rectangle<int> MidiImportDialog::box() const { return getLocalBounds().withSizeKeepingCentre (std::min (900, getWidth() - 40), std::min (600, getHeight() - 40)); }

void MidiImportDialog::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (.45f));
    const auto b = box();
    g.setColour (colours::bg1);
    g.fillRoundedRectangle (b.toFloat(), 12);
    g.setColour (colours::line);
    g.drawRoundedRectangle (b.toFloat().reduced (.5f), 12, 1);
    g.setColour (colours::ink);
    g.setFont (font (Face::groteskBold, 18));
    g.drawText (title, b.getX() + 20, b.getY() + 14, b.getWidth() - 40, 26, juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 13));
    g.drawText (file + dot + facts, b.getX() + 20, b.getY() + 42, b.getWidth() - 40, 18, juce::Justification::centredLeft, true);
    g.setColour (colours::ink);
    g.setFont (font (Face::interMedium, 13));
    g.drawText (whatText, b.getX() + 20, b.getBottom() - 46, b.getWidth() - 240, 30, juce::Justification::centredLeft, true);
    g.setColour (colours::dim);
    g.setFont (font (Face::interRegular, 12));
    if (quant.isVisible())
        g.drawText ("Quantize", quant.getX() - 70, quant.getY(), 66, quant.getHeight(), juce::Justification::centredRight, false);
    if (group.isVisible())
        g.drawText ("Patterns", group.getX() - 70, group.getY(), 66, group.getHeight(), juce::Justification::centredRight, false);
    if (len.isVisible())
        g.drawText ("Length", len.getX() - 70, len.getY(), 66, len.getHeight(), juce::Justification::centredRight, false);
}

void MidiImportDialog::resized()
{
    const auto b = box();
    auto inner = b.reduced (20, 0);
    inner.removeFromTop (68);
    auto bottom = inner.removeFromBottom (56);
    go.setBounds (bottom.removeFromRight (100).withSizeKeepingCentre (100, 32));
    bottom.removeFromRight (8);
    cancel.setBounds (bottom.removeFromRight (90).withSizeKeepingCentre (90, 32));
    // the options: two columns of ticks and choices
    auto opts = inner.removeFromBottom (channelMode ? 96 : 126).withTrimmedTop (8);
    auto left = opts.removeFromLeft (opts.getWidth() / 2), right = opts;
    for (auto* t : { &useTempo, &useKey, &place, &trim, &replace })
        if (t->isVisible())
            t->setBounds (left.removeFromTop (28));
    right.removeFromLeft (76);
    for (auto* c : { &quant, &group, &len })
        if (c->isVisible())
        {
            c->setBounds (right.removeFromTop (28).withWidth (220).reduced (0, 2));
            right.removeFromTop (4);
        }
    partsView.setBounds (inner);
    int y = 0;
    for (auto& r : rows)
    {
        r->setBounds (0, y, inner.getWidth() - 10, 62);
        y += 64;
    }
    partsList.setSize (inner.getWidth() - 10, y);
}

bool MidiImportDialog::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey)
    {
        if (onClose)
            onClose();
        return true;
    }
    if (k == juce::KeyPress::returnKey && go.isEnabled())
    {
        go.triggerClick();
        return true;
    }
    return true; // the window keeps the keys while it is open
}

void MidiImportDialog::visibilityChanged()
{
    if (! isVisible())
        stopListening(); // closed: the preview stops
}

void MidiImportDialog::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition()) && onClose)
        onClose();
}
} // namespace bb::ui
