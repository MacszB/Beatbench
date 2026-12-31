#include "ui/Toolbar.h"
#include "ui/Guide.h"

#include "ui/Icons.h"

namespace bb::ui
{
Toolbar::Toolbar()
{
    addAndMakeVisible (logo);
    hint.setFontHeight (14);
    addAndMakeVisible (hint);

    mode.setTooltip ("Pattern plays the selected pattern on repeat. Song plays the playlist. Shortcut: L");
    mode.onChange = [this] (bool song) { songMode = song; if (onMode) onMode (song); };
    addAndMakeVisible (mode);

    button ("play", "Play / pause. Shortcut: Space").onClick = [this] { if (onPlay) onPlay(); };
    button ("stop", "Stop and go back to the start").onClick = [this] { if (onStop) onStop(); };
    button ("rec", "Record what you play on MIDI keyboards into the channels they play (it starts playback)").onClick = [this] { if (onRecord) onRecord(); };
    button ("midi", "MIDI: blinks when a note comes in. Click for inputs, routes, splits and layers").onClick = [this] { if (onMidi) onMidi(); };
    tempo.setTooltip ("Tempo: drag up or down, scroll, or double-click to type a number");
    tempo.setBpm (120);
    tempo.onChange = [this] (double v) { if (onTempo) onTempo (v); };
    addAndMakeVisible (tempo);
    position.setTooltip ("Position: bar : beat : step");
    position.setText ("1:1:1");
    addAndMakeVisible (position);
    button ("metro", "Metronome: a click on every beat while playing").onClick = [this] { if (onMetronome) onMetronome(); };
    button ("ascBtn", "Sidechain: opens or closes the window where you switch the automatic sidechain on or off, draw its curve and pick the trigger");

    master.setTooltip ("Master volume");
    master.onValueChange = [this] { if (onMaster) onMaster (master.getValue()); };
    addAndMakeVisible (master);
    meter.setTooltip ("Master output level");
    addAndMakeVisible (meter);

    const auto windowHint = [] (const juce::String& what) { return what + " Right-click or Shift-click to keep it on top of the other windows."; };
    button ("list", windowHint ("Playlist: arrange patterns into a song (F5)."));
    button ("rack", windowHint ("Channel rack: build beats with steps (F6)."));
    button ("roll", windowHint ("Piano roll: write melodies and chords (F7)."));
    button ("mix", windowHint ("Mixer: levels, panning, EQ and effects (F9)."));
    button ("voc", windowHint ("Vocal studio: record or import vocals with noise cancel, auto-tune, voice changer, harmonies and presets (F8)."));
    button ("smp", windowHint ("Sampler: trim, fade, tune, stretch, loop and chop a sound of your own on a sampler channel."));
    button ("graph", windowHint ("Graph: make music from equations, one curve for every sound (F4)."));
    button ("browser", "Browser: sounds, patterns and grooves");
    button ("assist", "Assistant: ask where things are or for musical ideas");
    for (const auto& key : windowKeys)
    {
        auto* b = buttons[key].get();
        b->onClick = [this, key, b] { if (onWindowButton) onWindowButton (key, b->lastClick.isShiftDown() || b->lastClick.isPopupMenu()); };
    }
    buttons["ascBtn"]->onClick = [this] { auto& b = *buttons["ascBtn"]; if (onWindowButton) onWindowButton ("sc", b.lastClick.isShiftDown() || b.lastClick.isPopupMenu()); };

    button ("undo", "Undo (Ctrl+Z)").onClick = [this] { if (onUndo) onUndo(); };
    button ("redo", "Redo (Ctrl+Y)").onClick = [this] { if (onRedo) onRedo(); };
    button ("projBtn", "Save a copy, load a project, restore a backup or start over", "Project").onClick = [this] { if (onProject) onProject(); };
    button ("expBtn", "Export the song, the loop range or the current pattern", "Export").onClick = [this] { if (onExport) onExport(); };
    button ("setBtn", "Settings: look, audio, recording, editing, the assistant, export and storage (Ctrl+,)").onClick = [this] { if (onSettings) onSettings(); };
    button ("helpBtn", "Help: quick start and shortcuts").onClick = [this] { if (onHelp) onHelp(); };

    juce::Desktop::getInstance().addGlobalMouseListener (&hintWatcher);
}

Toolbar::~Toolbar() { juce::Desktop::getInstance().removeGlobalMouseListener (&hintWatcher); }

namespace
{
// icons of the native app's own buttons (index.html has none for them)
const char* nativeIcon (const juce::String& key)
{
    if (key == "rec")
        return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><circle cx="8" cy="8" r="4.6"/></svg>)svg";
    if (key == "midi")
        return R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><circle cx="8" cy="8" r="6" fill="none" stroke="currentColor" stroke-width="1.4"/><circle cx="5" cy="8" r="1"/><circle cx="11" cy="8" r="1"/><circle cx="6" cy="5.4" r="1"/><circle cx="10" cy="5.4" r="1"/><circle cx="8" cy="4.6" r="1"/><rect x="7" y="10.6" width="2" height="1.6"/></svg>)svg";
    return nullptr;
}
} // namespace

IconButton& Toolbar::button (const juce::String& key, const juce::String& hintText, const juce::String& label)
{
    const char* own = nativeIcon (key);
    auto b = std::make_unique<IconButton> (label.isNotEmpty() ? label : key, label.isNotEmpty() ? juce::String() : juce::String (own != nullptr ? own : icons::get (key.toStdString())));
    b->setButtonText (label);
    b->setTooltip (hintText);
    addAndMakeVisible (*b);
    auto& ref = *b;
    buttons[key] = std::move (b);
    return ref;
}

void Toolbar::setRecording (bool on) { buttons["rec"]->setAccentFill (on); }

void Toolbar::flashMidi (const juce::String& tooltip)
{
    buttons["midi"]->setAccentFill (true);
    buttons["midi"]->setTooltip (tooltip);
    juce::Component::SafePointer<Toolbar> self (this);
    juce::Timer::callAfterDelay (120, [self] { if (self != nullptr) self->buttons["midi"]->setAccentFill (false); });
}

void Toolbar::setPlaying (bool playing)
{
    buttons["play"]->setAccentFill (playing);
}

void Toolbar::setPinned (const juce::String& window, bool pinned)
{
    const auto key = window == "sc" ? juce::String ("ascBtn") : window;
    if (auto it = buttons.find (key); it != buttons.end())
        it->second->setPinnedDot (pinned);
}

void Toolbar::setKnobOptions (int dragSensitivity, bool wheel)
{
    master.setMouseDragSensitivity (dragSensitivity);
    master.setScrollWheelEnabled (wheel);
}

void Toolbar::showHintFor (const juce::MouseEvent& e)
{
    if (! hintsFromMouse)
        return;
    // the hint LCD shows the hint of the control under the mouse (shell.js hint bar)
    for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
    {
        if (auto* tip = dynamic_cast<juce::TooltipClient*> (c))
            if (const auto text = tip->getTooltip(); text.isNotEmpty())
            {
                hint.setText (text);
                return;
            }
        if (c->getProperties().contains ("ownHints"))
            return; // a painted view says itself what is under the mouse (an empty hint: the guide)
    }
    setHint ({}); // nothing with a hint under the mouse: the front window's guide
}

void Toolbar::paint (juce::Graphics& g)
{
    // #top: gradient #2b303a -> #22262e, bottom border #111418, a soft shadow
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b303a), 0, 0, juce::Colour (0xff22262e), 0, static_cast<float> (getHeight()), false));
    g.fillAll();
    g.setColour (juce::Colour (0xff111418));
    g.drawHorizontalLine (getHeight() - 1, 0, static_cast<float> (getWidth()));
}

int Toolbar::oneRowWidth() const
{
    const int transport = 84 + 6 + 42 + 6 + 42 + 6 + 32 + 6 + 120 + 6 + 90 + 6 + 32 + 6 + 32 + 6;
    const int masterGroup = 28 + 6 + 64 + 6 + 32;
    const int windows = windowKeys.size() * 38;
    const int ends = 4 * 38 + 2 * 76;
    return 24 + 130 + 10 + 240 + 10 + transport + 10 + masterGroup + 10 + windows + 10 + ends;
}

void Toolbar::setActive (const juce::String& window, bool open)
{
    const auto key = window == "sc" ? juce::String ("ascBtn") : window;
    if (auto it = buttons.find (key); it != buttons.end())
        it->second->setToggleState (open, juce::dontSendNotification);
}

void Toolbar::resized()
{
    // padding 7px 12px; 10px between groups, 6px inside a group; .tb 32, .tb.big 42x36, .lcd 34.
    // When one row does not fit, undo/redo, Project, Export, Settings and Help go to a second row.
    const bool wrap = getHeight() > 60;
    auto all = getLocalBounds().reduced (12, 7);
    auto area = wrap ? all.removeFromTop (36) : all;
    const auto place = [&] (juce::Component& c, int w, int h) { c.setBounds (area.removeFromLeft (w).withSizeKeepingCentre (w, h)); };
    const auto gapIn = [&] { area.removeFromLeft (6); };
    const auto gapOut = [&] { area.removeFromLeft (10); };

    const int transport = 84 + 6 + 42 + 6 + 42 + 6 + 32 + 6 + 120 + 6 + 90 + 6 + 32 + 6 + 32;
    const int windowsW = static_cast<int> (windowKeys.size()) * 38;
    // a small window: the window buttons go to the second row too (they used to run off the edge), then the
    // logo leaves and the meter gets shorter
    const bool windowsBelow = wrap && area.getWidth() < 140 + transport + 10 + 28 + 6 + 64 + 6 + 32 + 10 + windowsW;
    const int rest = 10 + 28 + 6 + 64 + 6 + 32 + 10 + (windowsBelow ? 0 : windowsW) + (wrap ? 0 : 10 + 4 * 38 + 2 * 76);
    const bool showLogo = area.getWidth() >= 140 + transport + rest;
    logo.setVisible (showLogo);
    if (showLogo)
    {
        place (logo, 130, 30);
        gapOut();
    }
    const int meterW = juce::jlimit (16, 64, 64 + area.getWidth() - transport - rest);
    // the hint says what is under the mouse: when the first row would squeeze it, it takes the rest of the
    // second row instead (a laptop's screen)
    const int hintW = area.getWidth() - transport - 10 - rest;
    const bool hintBelow = wrap && hintW < 360;
    if (! hintBelow)
    {
        place (hint, juce::jmax (120, hintW), 34);
        gapOut();
    }
    place (mode, 84, 34);
    gapIn();
    place (*buttons["play"], 42, 36);
    gapIn();
    place (*buttons["stop"], 42, 36);
    gapIn();
    place (*buttons["rec"], 32, 32);
    gapIn();
    place (tempo, 120, 34);
    gapIn();
    place (position, 90, 34);
    gapIn();
    for (const auto& k : transportAfterKeys)
    {
        place (*buttons[k], 32, 32);
        gapIn();
    }
    gapOut();
    place (master, 28, 28);
    gapIn();
    place (meter, meterW, 16);
    gapIn();
    place (*buttons["midi"], 32, 32);
    gapOut();
    const auto placeWindows = [&]
    {
        for (const auto& k : windowKeys)
        {
            place (*buttons[k], 32, 32);
            gapIn();
        }
    };
    if (! windowsBelow)
        placeWindows();
    if (wrap)
    {
        area = all.withTrimmedTop (6);
        area.setHeight (34);
        if (windowsBelow)
        {
            placeWindows();
            area.removeFromLeft (4);
        }
    }
    else
        gapOut();
    for (const auto& k : endKeys)
    {
        place (*buttons[k], k == "projBtn" || k == "expBtn" ? 70 : 32, 32);
        gapIn();
    }
    if (hintBelow)
    {
        gapOut();
        if (area.getWidth() >= 90) // (no room for even a few words: none)
            place (hint, juce::jmin (area.getWidth(), 900), 32);
        else
            hint.setBounds ({});
    }
}
void Toolbar::tagGuides()
{
    static const std::vector<std::pair<const char*, const char*>> ids { { "play", "play" }, { "stop", "stop" }, { "metro", "metronome" }, { "ascBtn", "auto-sc" },
                                                                        { "list", "btn-list" }, { "rack", "btn-rack" }, { "roll", "btn-roll" }, { "mix", "btn-mix" },
                                                                        { "voc", "btn-voc" }, { "smp", "btn-smp" }, { "graph", "btn-graph" }, { "browser", "btn-browser" }, { "assist", "btn-assist" },
                                                                        { "undo", "undo" }, { "projBtn", "project" }, { "expBtn", "export" }, { "setBtn", "settings" },
                                                                        { "helpBtn", "help" } };
    for (auto& [k, id] : ids)
        if (const auto it = buttons.find (k); it != buttons.end())
            ui::guide (*it->second, id);
    ui::guide (hint, "hint");
    ui::guide (position, "time");
    ui::guide (tempo, "tempo");
    ui::guide (mode, "mode");
    ui::guide (master, "master");
    // MIDI learn targets (right-click: MIDI learn)
    for (auto [k, t] : { std::pair<const char*, const char*> { "play", "play" }, { "stop", "stop" }, { "rec", "record" } })
        if (const auto it = buttons.find (k); it != buttons.end())
            it->second->getProperties().set ("midiTarget", t);
    tempo.getProperties().set ("midiTarget", "tempo");
    master.getProperties().set ("midiTarget", "master.vol");
}
} // namespace bb::ui
