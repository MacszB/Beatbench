#include "app/MainComponent.h"

#include "engine/RenderOne.h"
#include "engine/SongRender.h"
#include "io/WavWriter.h"
#include "io/Mp3Writer.h"
#include "sampler/SampleStore.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "platform/AppPaths.h"

namespace bb
{
namespace
{
// Colour tokens from style.css (plan: Native UI > Look). The full
// BeatbenchLookAndFeel arrives in Phase 3.
const juce::Colour bg0 { 0xff171a20 };
const juce::Colour bg2 { 0xff242932 };
const juce::Colour line { 0xff353c48 };
const juce::Colour ink { 0xffdfe3ea };
const juce::Colour dim { 0xff929bad };
const juce::Colour mint { 0xff5fd6bd };
const juce::Colour coral { 0xffff7a85 };

constexpr auto deviceStateFile = "audio-device.xml";
} // namespace

DebugView::DebugView (AudioEngine& e) : engine (e)
{
    deviceLabel.setColour (juce::Label::textColourId, dim);
    deviceLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (deviceLabel);
    settingsButton.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    addAndMakeVisible (settingsButton);
    toneButton.onClick = [this] { engine.setTestToneEnabled (toneButton.getToggleState()); };
    addAndMakeVisible (toneButton);
    abPanel = std::make_unique<SoundAbPanel> (engine);
    addAndMakeVisible (*abPanel);
    setSize (980, 760);
}

void DebugView::paint (juce::Graphics& g)
{
    g.fillAll (bg0);
    g.setColour (bg2);
    g.fillRoundedRectangle (meterArea.toFloat(), 4.0f);
    g.setColour (line);
    g.drawRoundedRectangle (meterArea.toFloat(), 4.0f, 1.0f);
    const auto db = juce::Decibels::gainToDecibels (meterLevel, -60.0f);
    const auto fraction = juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);
    auto bar = meterArea.reduced (3).toFloat();
    g.setColour (meterLevel > 0.98f ? coral : mint);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * fraction), 3.0f);
    g.setColour (ink);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (meterLevel > 0.0f ? juce::String (db, 1) + " dBFS" : juce::String ("silence"), meterArea.reduced (8, 0), juce::Justification::centredRight);
}

void DebugView::resized()
{
    auto area = getLocalBounds().reduced (24, 16);
    auto buttons = area.removeFromTop (32);
    settingsButton.setBounds (buttons.removeFromLeft (160));
    buttons.removeFromLeft (16);
    toneButton.setBounds (buttons.removeFromLeft (320));
    area.removeFromTop (12);
    meterArea = area.removeFromTop (28);
    area.removeFromTop (12);
    deviceLabel.setBounds (area.removeFromTop (110));
    area.removeFromTop (8);
    abPanel->setBounds (area.expanded (24, 0).withBottom (getHeight()));
}

// ---------------------------------------------------------------------------
MainComponent::MainComponent() : settings (platform::getAppDataFile ("settings.json"))
{
    addAndMakeVisible (toolbar);
    addAndMakeVisible (workspace);
    addChildComponent (browser);
    addChildComponent (assistant);
    browser.setProject (state.project());
    sampler::SampleStore::shared().setFolder (platform::getAppDataFile ("samples"));
    state.onChange = [this]
    {
        // the samples this project plays, loaded here so the render thread never reads the disk
        if (auto* chans = js::get (state.project(), "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "type").toString() == "sampler")
                {
                    const auto smp = js::get (c, "smp");
                    sampler::SampleStore::shared().find (js::get (smp, "sid").toString(), js::truthy (js::get (smp, "rev")));
                }
        browser.setProject (state.project());
        live.setProject (state.project());
        rack.refresh();
        roll.refresh();
        playlist.refresh();
        mixerView.refresh();
        toolbar.setBpm (static_cast<double> (js::get (state.project(), "bpm")));
        toolbar.setSongMode (js::get (state.project(), "mode").toString() == "song");
        toolbar.setMaster (static_cast<double> (js::get (state.project(), "master")));
        autosaveDue = juce::Time::getMillisecondCounterHiRes() + 400;
    };
    engine.setLivePlayer (&live);
    workspace.window ("rack").setContent (&rack);
    workspace.window ("roll").setContent (&roll);
    workspace.window ("list").setContent (&playlist);
    workspace.window ("mix").setContent (&mixerView);
    mixerView.masterLevel = [this] { return meterLevel; };
    playlist.playheadStep = [this] { return live.isPlaying() ? live.currentStep() : -1.0; };
    playlist.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    roll.onAudition = [this] (const juce::var& ch, int pitch)
    {
        const auto type = js::get (ch, "type").toString();
        if (! live.isPlaying() && static_cast<bool> (settings.get ("audition")) && type != "vocal" && type != "sampler")
            previewSound (type, pitch + (js::truthy (js::get (ch, "tune")) ? static_cast<double> (js::get (ch, "tune")) : 0.0));
    };
    roll.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    rack.onAudition = [this] (const juce::var& ch)
    {
        // A.audition: hear the channel (not while playing, and only if "Play sounds while editing" is on)
        const auto type = js::get (ch, "type").toString();
        if (! live.isPlaying() && static_cast<bool> (settings.get ("audition")) && type != "vocal" && type != "sampler")
            previewSound (type);
    };
    rack.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    rack.onToast = [this] (const juce::String& t) { toast.show (t, [this] { undo (false); }); };
    state.changed(); // show the project's tempo, mode and master; the player gets it
    toolbar.setBpm (static_cast<double> (js::get (state.project(), "bpm")));
    toolbar.onPlay = [this] { togglePlay(); };
    toolbar.onProject = [this] { showProjectMenu(); };
    toolbar.onExport = [this] { showExportMenu(); };
    toolbar.onStop = [this] { live.stop(); toolbar.setPlaying (false); toolbar.setPosition ("1:1:1"); };
    toolbar.onTempo = [this] (double bpm) { edit ([bpm] (juce::var& S) { js::set (S, "bpm", bpm); }, true); };
    toolbar.onMode = [this] (bool song) { edit ([song] (juce::var& S) { js::set (S, "mode", song ? "song" : "pattern"); }); };
    toolbar.onMaster = [this] (double v) { edit ([v] (juce::var& S) { js::set (S, "master", v); }, true); };
    toolbar.onUndo = [this] { undo (false); };
    toolbar.onRedo = [this] { undo (true); };
    browser.onPreview = [this] (const juce::String& id) { previewSound (id); };
    browser.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    browser.onOpenCategoriesChanged = [this] { saveUiState(); };
    assistant.onClose = [this] { setSidePanels (showBrowser, false); };
    {
        // the side panels' state (shell.js B.L.sb / B.L.sa, B.L.bopen); first run: both open
        const auto ui = juce::JSON::parse (platform::getAppDataFile ("ui.json"));
        if (ui.isObject())
        {
            showBrowser = ui["browser"];
            showAssistant = ui["assistant"];
            juce::StringArray cats;
            if (auto* a = ui["openCategories"].getArray())
                for (auto& c : *a)
                    cats.add (c.toString());
            browser.setOpenCategories (cats);
        }
        browser.setVisible (showBrowser);
        assistant.setVisible (showAssistant);
    }
    toolbar.setHint ("Beatbench native: hover over anything to see what it does");
    toolbar.onSettings = [this] { showSettings(); };
    addChildComponent (settingsPanel);
    addChildComponent (toast);
    settingsPanel.onClose = [this] { settingsPanel.setVisible (false); grabKeyboardFocus(); };
    settingsPanel.onAudioSettings = [this] { showAudioSettings(); };
    settingsPanel.onResetLayout = [this] { workspace.layout().resetToDefaults(); workspace.resized(); toast.show ("The windows are back where they start"); };
    settings.onChange = [this] (const juce::String& key) { applySetting (key); };
    workspace.onToast = [this] (const juce::String& t) { toast.show (t); };
    applySetting ("*");
    toolbar.onHelp = [this] { showHelpMenu(); };
    toolbar.onWindowButton = [this] (const juce::String& id, bool pin) { windowButton (id, pin); };
    workspace.onLayoutChanged = [this] { updatePinDots(); };
    workspace.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    debugView.onAudioSettings = [this] { showAudioSettings(); };
    setWantsKeyboardFocus (true);
    addMouseListener (&focusReturn, true);
    // keyboard focus starts on the main view (F5-F9 work, the browser's search shows its placeholder)
    juce::MessageManager::callAsync ([self = juce::Component::SafePointer<MainComponent> (this)] { if (self != nullptr) self->grabKeyboardFocus(); });

    // Beatbench.exe --ab-selftest <sound id>: play that sound's A/B through the open device, write
    // what happened to %TEMP%\beatbench-ab-selftest.txt and quit (a check without clicking).
    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
    if (const int i = args.indexOf ("--ab-selftest"); i >= 0 && i + 1 < args.size())
    {
        const auto id = args[i + 1];
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (2000, [self, id]
        {
            if (self == nullptr)
                return;
            self->selfTestPeak = 0.0f;
            const auto started = self->debugView.ab().selfTest (id);
            juce::Timer::callAfterDelay (2500, [self, started]
            {
                if (self == nullptr)
                    return;
                const auto report = started + "\npeak while playing: " + juce::String (self->selfTestPeak, 4) + "\nstill playing: "
                                  + juce::String (self->engine.isClipPlaying() ? "yes" : "no") + "\n";
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-ab-selftest.txt").replaceWithText (report);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --play-selftest: play the open project for 4 s through the device, write the output
    // peak and the playhead to %TEMP%\beatbench-play-selftest.txt and quit.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--play-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (2000, [self]
        {
            if (self == nullptr)
                return;
            self->selfTestPeak = 0.0f;
            self->togglePlay();
            juce::Timer::callAfterDelay (4000, [self]
            {
                if (self == nullptr)
                    return;
                const auto report = "playing: " + juce::String (self->live.isPlaying() ? "yes" : "no") + "\npeak: " + juce::String (self->selfTestPeak, 4)
                                  + "\nstep heard: " + juce::String (self->live.currentStep(), 2) + "\n";
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-play-selftest.txt").replaceWithText (report);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --roll-selftest: select the first channel with notes and its pattern, open the piano
    // roll, press Ctrl+A then Up through the key handler, report the pitches to
    // %TEMP%\beatbench-roll-selftest.txt and quit.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--roll-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            auto& S = self->state.project();
            juce::String chId, patId;
            for (auto& p : *js::get (S, "patterns").getArray())
                if (auto* data = js::get (p, "data").getDynamicObject())
                    for (auto& cell : data->getProperties())
                        if (chId.isEmpty() && js::get (cell.value, "notes").size() > 0)
                        {
                            chId = cell.name.toString();
                            patId = js::get (p, "id").toString();
                        }
            js::set (S, "sel", chId);
            js::set (S, "cur", patId);
            self->state.changed();
            if (! self->workspace.layout().win ("roll").open)
                self->workspace.toggle ("roll");
            const auto pitches = [self, chId, patId]
            {
                juce::StringArray a;
                for (auto& n : *js::get (js::get (js::get (model::pat (self->state.project(), patId), "data"), chId), "notes").getArray())
                    a.add (juce::String (static_cast<int> (js::toNumber (n, "p"))));
                return a.joinIntoString (" ");
            };
            const auto before = pitches();
            const bool a = self->handleKey (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
            const bool up = self->handleKey (juce::KeyPress (juce::KeyPress::upKey));
            const auto after = pitches();
            // Ctrl+Q quantizes the selection: nudge one note off the grid first, then quantize it back
            if (auto* ns = js::get (js::get (js::get (model::pat (self->state.project(), patId), "data"), chId), "notes").getArray())
                js::set (ns->getReference (0), "s", js::toNumber (ns->getReference (0), "s") + .375);
            const bool q = self->handleKey (juce::KeyPress ('q', juce::ModifierKeys::commandModifier, 0));
            const double s0 = js::toNumber (js::get (js::get (js::get (model::pat (self->state.project(), patId), "data"), chId), "notes")[0], "s");
            const bool undone = self->state.undo();
            const auto report = "channel " + chId + ", pattern " + patId + ", front " + self->workspace.layout().front() + "\nbefore: " + before + "\nafter Ctrl+A, Up (handled "
                              + juce::String (a ? "yes" : "no") + "/" + juce::String (up ? "yes" : "no") + "): " + after + "\nafter undo (" + juce::String (undone ? "yes" : "no") + "): " + pitches() + "\nCtrl+Q handled " + juce::String (q ? "yes" : "no") + ", first note start after quantize: " + juce::String (s0) + "\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-roll-selftest.txt").replaceWithText (report);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --list-selftest: drive the playlist through its own mouse handlers with made-up events
    // (no real input): place the current pattern on Track 5 at bar 3, drag it a bar right, then
    // right-click it away; report the clips to %TEMP%\beatbench-list-selftest.txt and quit.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--list-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            auto& pl = self->playlist;
            const auto ev = [&pl] (juce::Point<float> p, juce::ModifierKeys mods, juce::Point<float> down)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 0, 0, 0, 0, 0, &pl, &pl, juce::Time::getCurrentTime(), down,
                                         juce::Time::getCurrentTime(), 1, false);
            };
            const auto describe = [self]
            {
                juce::StringArray a;
                for (auto& k : *js::get (self->state.project(), "clips").getArray())
                    a.add ("t" + juce::String (static_cast<int> (js::toNumber (k, "t"))) + "@" + juce::String (js::toNumber (k, "s")));
                return a.joinIntoString (" ");
            };
            const auto sw = 64.0f / 16; // default zoom: 64 px a bar
            const juce::Point<float> at (ui::Playlist::TLW + 32 * sw + 10, ui::Playlist::RU + 4 * 50 + 25), right = at + juce::Point<float> (16 * sw, 0);
            const auto before = describe();
            const auto left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
            pl.mouseDown (ev (at, left, at));
            const auto placed = describe();
            pl.mouseDown (ev (at, left, at)); // grab the new clip
            pl.mouseDrag (ev (right, left, at));
            pl.mouseUp (ev (right, {}, at));
            const auto moved = describe();
            pl.mouseDown (ev (right, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), right));
            const auto deleted = describe();
            // Ctrl+A then Ctrl+B: every clip duplicated after the selection (rounded up to the bar)
            const int count0 = js::get (self->state.project(), "clips").size();
            const bool sa = pl.handleKey (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0), 'a');
            const bool dup = pl.handleKey (juce::KeyPress ('b', juce::ModifierKeys::commandModifier, 0), 'b');
            const int count1 = js::get (self->state.project(), "clips").size();
            const auto report = "before: " + before + "\nplaced: " + placed + "\nmoved: " + moved + "\ndeleted: " + deleted + "\nCtrl+A " + juce::String (sa ? "yes" : "no") + ", Ctrl+B " + juce::String (dup ? "yes" : "no") + ": clips " + juce::String (count0) + " -> " + juce::String (count1) + "\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-list-selftest.txt").replaceWithText (report);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --mix-selftest: open the mixer, select the first channel's strip with a made-up click,
    // save a picture of the app to %TEMP%\beatbench-mix-selftest.png and quit (no real input).
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--mix-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            if (! self->workspace.layout().win ("mix").open)
                self->workspace.toggle ("mix");
            auto& mv = self->mixerView;
            const juce::Point<float> p (8 + (ui::MixerView::stripW + 6) * 1 + ui::MixerView::stripW / 2.0f, 20);
            mv.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
                                            &mv, &mv, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false));
            juce::Timer::callAfterDelay (500, [self]
            {
                if (self == nullptr)
                    return;
                const auto img = self->createComponentSnapshot (self->getLocalBounds());
                juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-mix-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (img, out);
                out.flush();
                // and the channel rack on its own (it may be under the mixer)
                juce::FileOutputStream rackOut (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rack-selftest.png"));
                rackOut.setPosition (0);
                rackOut.truncate();
                juce::PNGImageFormat().writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), rackOut);
                rackOut.flush();
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --export-selftest: export the demo song to WAV and FLAC in %TEMP%, read both back,
    // write %TEMP%\beatbench-export-selftest.txt and quit.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--export-selftest"))
    {
        juce::Thread::launch ([project = js::deepCopy (state.project())]
        {
            const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            juce::String report;
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            report << "LAME " << io::lameVersion() << "\n";
            for (const juce::String format : { "wav", "flac", "mp3" })
            {
                const auto f = tmp.getChildFile ("beatbench-export-selftest." + format);
                double seconds = 0;
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                const auto err = renderToFile (project, "song", format, 48000, true, 192, f, &seconds);
                const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
                std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
                float lo = 0, hi = 0, lo2 = 0, hi2 = 0;
                if (rd != nullptr)
                    rd->readMaxLevels (0, rd->lengthInSamples, lo, hi, lo2, hi2);
                hi = std::max ({ hi, hi2, -lo, -lo2 });
                report << format << ": " << (err.isEmpty() ? "ok" : err) << ", rendered " << juce::String (seconds, 2) << " s in "
                       << juce::String (ms / 1000, 2) << " s, file " << f.getSize() << " bytes, read back "
                       << (rd != nullptr ? juce::String (rd->lengthInSamples / rd->sampleRate, 2) + " s at " + juce::String (rd->sampleRate) + " Hz, "
                                               + juce::String (rd->bitsPerSample) + " bit, peak " + juce::String (hi, 3)
                                         : juce::String ("FAILED"))
                       << "\n";
            }
            tmp.getChildFile ("beatbench-export-selftest.txt").replaceWithText (report);
            juce::MessageManager::callAsync ([] { juce::JUCEApplicationBase::quit(); });
        });
    }
    initialiseAudio();
    for (auto& arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
        if (arg.endsWith ("-selftest"))
            persist = false;
    if (persist)
    {
        // the project you had open last time (core.js keeps it in localStorage)
        juce::String json;
        model::ProjectFile pf;
        if (const auto f = platform::getAppDataFile ("autosave.json"); f.existsAsFile() && model::loadProjectText (f, json).wasOk() && model::readProjectText (json, pf).wasOk())
        {
            state.setProject (pf.project);
            state.changed();
        }
        if (const auto last = settings.get ("lastProject").toString(); last.isNotEmpty() && juce::File (last).existsAsFile())
            projectFile = juce::File (last);
        autosaveDue = 0;
    }
    lastBackup = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (30);
    updatePinDots();
    setSize (1560, 900); // below about 1500 px the toolbar wraps onto a second row
}

MainComponent::~MainComponent()
{
    if (persist)
    {
        if (autosaveDue > 0)
            autosaveNow();
        model::Backups (platform::getAppDataFile ("backups")).add (model::projectToJson (state.project()), static_cast<int> (settings.get ("bkKeep")), false);
    }
    removeMouseListener (&focusReturn);
    engine.setLivePlayer (nullptr);
    if (keyTarget != nullptr)
        keyTarget->removeKeyListener (&keyListener);
    stopTimer();
    if (debugWindow != nullptr)
        debugWindow->clearContentComponent();
    deviceManager.removeChangeListener (this);
    deviceManager.removeAudioCallback (&engine);
    deviceManager.closeAudioDevice();
}

void MainComponent::initialiseAudio()
{
    const auto stateFile = platform::getAppDataFile (deviceStateFile);
    std::unique_ptr<juce::XmlElement> saved;
    if (stateFile.existsAsFile())
        saved = juce::XmlDocument::parse (stateFile);

    // Default sample rate 48 kHz; the device's own rate wins (plan: Open decisions).
    juce::AudioDeviceManager::AudioDeviceSetup preferred;
    preferred.sampleRate = 48000.0;

    auto error = deviceManager.initialise (2, 2, saved.get(), true, {}, saved != nullptr ? nullptr : &preferred);
    juce::AudioDeviceManager::AudioDeviceSetup firstRunSetup;

    // First run: prefer the Steinberg/Yamaha ASIO driver (UR22mkII) when the
    // build has ASIO and the driver is installed; otherwise stay on WASAPI.
    if (saved == nullptr)
    {
        for (auto* type : deviceManager.getAvailableDeviceTypes())
        {
            if (type->getTypeName() != "ASIO")
                continue;

            type->scanForDevices();
            for (auto& name : type->getDeviceNames())
            {
                if (name.containsIgnoreCase ("Yamaha") || name.containsIgnoreCase ("Steinberg"))
                {
                    deviceManager.setCurrentAudioDeviceType ("ASIO", true);
                    auto setup = deviceManager.getAudioDeviceSetup();
                    setup.outputDeviceName = name;
                    setup.inputDeviceName = name;
                    setup.sampleRate = 48000.0;
                    firstRunSetup = setup;
                    error = deviceManager.setAudioDeviceSetup (setup, true);
                    break;
                }
            }
        }
    }

    if (error.isNotEmpty())
    {
        DBG ("Audio device: " << error); // the label shows "No audio device open"
    }

    // Some ASIO drivers (Yamaha Steinberg USB, as on the UR22mkII) answer a
    // sample-rate change with kAsioResetRequest and refuse their buffers until the
    // driver is reloaded. AudioDeviceManager drops the failed device, so JUCE's own
    // reset timer never runs. Retry once with a fresh device: the hardware is at the
    // new rate by then, so no reset is needed. (bb-cli play-tone does the same.)
    if (error.isNotEmpty() && deviceManager.getCurrentAudioDeviceType() == "ASIO")
    {
        const auto requested = firstRunSetup;
        const bool hadSavedState = saved != nullptr;
        juce::Component::SafePointer<MainComponent> safeThis (this);
        juce::Timer::callAfterDelay (600, [safeThis, requested, hadSavedState]
        {
            if (safeThis == nullptr || safeThis->deviceManager.getCurrentAudioDevice() != nullptr)
                return;

            juce::String retryError;
            if (hadSavedState)
            {
                auto state = juce::XmlDocument::parse (platform::getAppDataFile (deviceStateFile));
                retryError = safeThis->deviceManager.initialise (2, 2, state.get(), true);
            }
            else
            {
                retryError = safeThis->deviceManager.setAudioDeviceSetup (requested, true);
            }

            if (retryError.isNotEmpty())
            {
                DBG ("Audio device retry: " << retryError);
            }
            safeThis->updateDeviceLabel();
        });
    }

    deviceManager.addAudioCallback (&engine);
    deviceManager.addChangeListener (this);
    if (deviceManager.getCurrentAudioDevice() != nullptr)
        saveDeviceState();
    updateDeviceLabel();
}

void MainComponent::saveDeviceState()
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (platform::getAppDataFile (deviceStateFile));
}

void MainComponent::showAudioSettings()
{
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (deviceManager,
                                                                         0, 2,   // inputs
                                                                         2, 2,   // outputs
                                                                         true,   // MIDI inputs
                                                                         false,  // MIDI output
                                                                         true,   // stereo pairs
                                                                         false); // advanced options
    selector->setSize (520, 460);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector.release());
    options.dialogTitle = "Audio settings";
    options.dialogBackgroundColour = bg2;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.componentToCentreAround = this;
    options.launchAsync();
}

void MainComponent::updateDeviceLabel()
{
    juce::String text;
    if (auto* device = deviceManager.getCurrentAudioDevice())
    {
        text << "Driver: " << device->getTypeName() << "\n"
             << "Device: " << device->getName() << "\n"
             << "Sample rate: " << juce::String (device->getCurrentSampleRate(), 0) << " Hz\n"
             << "Buffer: " << device->getCurrentBufferSizeSamples() << " samples ("
             << juce::String (1000.0 * device->getCurrentBufferSizeSamples() / device->getCurrentSampleRate(), 1)
             << " ms)\n"
             << "Output latency: " << juce::String (1000.0 * device->getOutputLatencyInSamples() / device->getCurrentSampleRate(), 1)
             << " ms";
    }
    else
    {
        text << "No audio device open. Use Audio settings to pick one.";
    }

    text << "\n\nASIO in this build: "
         << (JUCE_ASIO ? "yes, headers " BB_ASIO_SOURCE : "no (BB_ASIO=OFF, WASAPI only)");
    debugView.setDeviceText (text);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    updateDeviceLabel();
    saveDeviceState();
}

void MainComponent::timerCallback()
{
    const auto peak = engine.getOutputPeak();
    selfTestPeak = std::max (selfTestPeak, peak);
    meterLevel = std::max (peak, meterLevel * 0.85f);
    toolbar.setMeter (meterLevel, meterLevel);
    if (live.isPlaying())
    {
        // bar : beat : step of what is being heard
        const auto step = std::max (0.0, live.currentStep());
        const int s = static_cast<int> (step);
        toolbar.setPosition (juce::String (s / 16 + 1) + ":" + juce::String (s % 16 / 4 + 1) + ":" + juce::String (s % 4 + 1));
    }
    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        state.endGesture(); // a knob drag or tempo drag is one undo step
    debugView.setMeter (meterLevel);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (persist && autosaveDue > 0 && now >= autosaveDue && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        autosaveNow();
    if (const int every = static_cast<int> (settings.get ("bkEvery")); persist && every > 0 && now - lastBackup >= every * 60000.0 - 500)
    {
        lastBackup = now;
        model::Backups (platform::getAppDataFile ("backups")).add (model::projectToJson (state.project()), static_cast<int> (settings.get ("bkKeep")), false);
    }
    if (workspace.layout().win ("mix").open)
        mixerView.repaint (0, 0, mixerView.getWidth(), ui::MixerView::stripH + 10);
}

void MainComponent::paint (juce::Graphics& g) { g.fillAll (bg0); }

void MainComponent::resized()
{
    auto area = getLocalBounds();
    toolbar.setBounds (area.removeFromTop (toolbar.heightForWidth (getWidth())));
    if (showBrowser)
        browser.setBounds (area.removeFromLeft (ui::Browser::width));
    if (showAssistant)
        assistant.setBounds (area.removeFromRight (ui::AssistantDock::width));
    workspace.setBounds (area);
    settingsPanel.setBounds (getLocalBounds());
}

void MainComponent::windowButton (const juce::String& id, bool pin)
{
    if (id == "browser" || id == "assist")
    {
        setSidePanels (id == "browser" ? ! showBrowser : showBrowser, id == "assist" ? ! showAssistant : showAssistant);
        return;
    }
    if (pin)
        workspace.pin (id);
    else
        workspace.toggle (id);
}

void MainComponent::setSidePanels (bool browserOn, bool assistantOn)
{
    showBrowser = browserOn;
    showAssistant = assistantOn;
    browser.setVisible (browserOn);
    assistant.setVisible (assistantOn);
    resized();
    updatePinDots();
    saveUiState();
}

void MainComponent::saveUiState() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("browser", showBrowser);
    o->setProperty ("assistant", showAssistant);
    juce::Array<juce::var> cats;
    for (auto& c : browser.openCategories())
        cats.add (c);
    o->setProperty ("openCategories", cats);
    platform::getAppDataFile ("ui.json").replaceWithText (juce::JSON::toString (juce::var (o)));
}

void MainComponent::previewSound (const juce::String& id, std::optional<double> pitch)
{
    // the browser's preview: the sound on its own, at the device's rate (the web app plays it through a
    // preview strip; that comes with the live engine)
    engine::RenderOneOptions o;
    o.sampleRate = engine.getSampleRate();
    o.seconds = 2.5;
    o.pitch = pitch;
    if (pitch)
        o.duration = .3; // a note, as A.audition (step sounds keep their own length)
    const auto x = engine::renderOne (id, o);
    auto clip = std::make_shared<AudioEngine::Clip>();
    clip->left.resize (x.size());
    for (size_t i = 0; i < x.size(); ++i)
        clip->left[i] = x[i] * 0.64f; // the preview strip's level (A.preview: out .64)
    clip->right = clip->left;
    engine.playClip (std::move (clip));
}

void MainComponent::updatePinDots()
{
    for (const auto& id : ui::WindowLayout::ids())
    {
        toolbar.setPinned (id, workspace.layout().win (id).top);
        toolbar.setActive (id, workspace.layout().win (id).open);
    }
    toolbar.setActive ("browser", showBrowser);
    toolbar.setActive ("assist", showAssistant);
}

void MainComponent::parentHierarchyChanged()
{
    if (keyTarget != nullptr)
        keyTarget->removeKeyListener (&keyListener);
    keyTarget = getTopLevelComponent();
    if (keyTarget != nullptr && keyTarget != this)
        keyTarget->addKeyListener (&keyListener);
}

bool MainComponent::handleKey (const juce::KeyPress& key)
{
    // Ctrl+letter can arrive as its control character (Ctrl+Z as code 26): use the letter
    const int keyCode = key.getKeyCode();
    const juce::juce_wchar letter = key.getModifiers().isCtrlDown() && keyCode >= 1 && keyCode <= 26 ? static_cast<juce::juce_wchar> ('a' + keyCode - 1)
                                                                                         : juce::CharacterFunctions::toLowerCase (static_cast<juce::juce_wchar> (keyCode));
    const bool ctrlOnly = key.getModifiers().isCommandDown() && ! key.getModifiers().isShiftDown() && ! key.getModifiers().isAltDown();
    const bool ctrlShift = key.getModifiers().isCommandDown() && key.getModifiers().isShiftDown();
    // F5-F9 toggle the windows, as in the web app (and FL Studio)
    static const std::pair<int, const char*> keys[] = { { juce::KeyPress::F5Key, "list" }, { juce::KeyPress::F6Key, "rack" },
                                                         { juce::KeyPress::F7Key, "roll" }, { juce::KeyPress::F8Key, "voc" },
                                                         { juce::KeyPress::F9Key, "mix" } };
    for (const auto& [code, id] : keys)
        if (key.getKeyCode() == code)
        {
            workspace.toggle (id);
            return true;
        }
    if (key == juce::KeyPress (juce::KeyPress::F12Key))
    {
        showDebug();
        return true;
    }
    // the front window's own keys first (piano roll: selection, copy, paste, nudge)
    if (workspace.layout().front() == "roll" && workspace.layout().win ("roll").open && roll.handleKey (key, letter))
        return true;
    if (workspace.layout().front() == "list" && workspace.layout().win ("list").open && playlist.handleKey (key, letter))
        return true;
    // the keyboard map (settings.js KEYS, "Everywhere")
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == ',' || key.getTextCharacter() == ','))
    {
        showSettings();
        return true;
    }
    if (key == juce::KeyPress (juce::KeyPress::spaceKey))
    {
        togglePlay();
        return true;
    }
    if (key == juce::KeyPress ('l'))
    {
        toolbar.toggleMode();
        return true;
    }
    if ((ctrlOnly || ctrlShift) && letter == 's')
    {
        saveProject (ctrlShift || projectFile == juce::File());
        return true;
    }
    if (ctrlOnly && letter == 'o')
    {
        showProjectMenu();
        return true;
    }
    if (ctrlOnly && letter == 'z')
    {
        undo (false);
        return true;
    }
    if ((ctrlOnly && letter == 'y') || (ctrlShift && letter == 'z'))
    {
        undo (true);
        return true;
    }
    if (key.getTextCharacter() == '?')
    {
        showHelpMenu();
        return true;
    }
    return false;
}

void MainComponent::showExportMenu()
{
    // export.js: the song, the loop range or the current pattern (MP3 comes with LAME)
    juce::PopupMenu m;
    for (auto [what, label] : { std::pair<const char*, const char*> { "song", "the song" }, { "loop", "the loop range" }, { "pattern", "the current pattern" } })
    {
        juce::PopupMenu sub;
        for (auto f : { "mp3", "wav", "flac" })
            sub.addItem (juce::String (f).toUpperCase() + "...", [this, w = juce::String (what), f] { exportAudio (w, f); });
        m.addSubMenu (juce::String ("Export ") + label, sub);
    }
    m.addSeparator();
    m.addItem ("MP3 encoding by LAME, LGPL licensed (lame.sourceforge.io)", [] { juce::URL ("https://lame.sourceforge.io/").launchInDefaultBrowser(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolbar));
}

void MainComponent::exportAudio (const juce::String& what, const juce::String& format)
{
    const auto ext = format;
    chooser = std::make_unique<juce::FileChooser> ("Export", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Beatbench " + what + "." + ext), "*." + ext);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, what, format, ext] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (file == juce::File())
            return;
        file = file.withFileExtension (ext);
        toast.show ("Exporting " + file.getFileName() + "...");
        const double rate = static_cast<double> (settings.get ("expRate"));
        const bool tail = static_cast<bool> (settings.get ("expTail"));
        const int kbps = static_cast<int> (settings.get ("expKbps"));
        const auto project = js::deepCopy (state.project());
        juce::Component::SafePointer<MainComponent> self (this);
        // render off the message thread, then write the file and say so
        juce::Thread::launch ([self, project, what, format, rate, tail, kbps, file]
        {
            double seconds = 0;
            const auto error = renderToFile (project, what, format, rate, tail, kbps, file, &seconds);
            juce::MessageManager::callAsync ([self, file, error, seconds]
            {
                if (self != nullptr)
                    self->toast.show (error.isNotEmpty() ? error : "Exported " + file.getFileName() + " (" + juce::String (seconds, 1) + " s)");
            });
        });
    });
}

juce::String MainComponent::renderToFile (const juce::var& project, const juce::String& what, const juce::String& format, double sampleRate, bool tail, int kbps, const juce::File& file, double* seconds)
{
    engine::SongRenderOptions o;
    o.what = what;
    o.sampleRate = sampleRate;
    o.tail = tail;
    const auto r = engine::renderSong (project, o);
    if (seconds != nullptr)
        *seconds = r.seconds;
    const double gain = engine::exportGain (r.left, r.right); // export.js: down only if the peak is above -0.2 dB
    juce::AudioBuffer<float> buffer (2, static_cast<int> (r.left.size()));
    buffer.copyFrom (0, 0, r.left.data(), buffer.getNumSamples(), static_cast<float> (gain));
    buffer.copyFrom (1, 0, r.right.data(), buffer.getNumSamples(), static_cast<float> (gain));
    if (format == "mp3")
    {
        const auto w = io::writeMp3 (file, buffer, sampleRate, kbps);
        return w.failed() ? w.getErrorMessage() : juce::String();
    }
    if (format == "wav")
    {
        const auto w = io::writeWav (file, buffer, sampleRate, 24);
        return w.failed() ? w.getErrorMessage() : juce::String();
    }
    file.deleteFile();
    juce::FlacAudioFormat flacFormat;
    std::unique_ptr<juce::OutputStream> out (file.createOutputStream());
    const auto opts = juce::AudioFormatWriterOptions{}.withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (24);
    auto writer = out != nullptr ? flacFormat.createWriterFor (out, opts) : nullptr;
    if (writer == nullptr)
        return "Could not write " + file.getFullPathName();
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return {};
}

void MainComponent::autosaveNow()
{
    autosaveDue = 0;
    platform::getAppDataFile ("autosave.json").replaceWithText (model::projectToJson (state.project()));
}

void MainComponent::openProject (const juce::File& f)
{
    juce::String json;
    model::ProjectFile pf;
    auto r = model::loadProjectText (f, json);
    if (r.wasOk())
        r = model::readProjectText (json, pf);
    if (r.failed())
    {
        toast.show (r.getErrorMessage());
        return;
    }
    live.stop();
    state.restore (model::projectToJson (pf.project)); // undoable, like loading in the web app
    projectFile = f.hasFileExtension ("bbz") ? f : juce::File();
    settings.set ("lastProject", projectFile.getFullPathName());
    toast.show ("Opened " + f.getFileName() + ". Ctrl+Z goes back to what you had.", [this] { undo (false); });
}

void MainComponent::saveProject (bool askForFile)
{
    const auto write = [this] (juce::File f)
    {
        f = f.withFileExtension ("bbz");
        if (const auto r = model::saveBbz (f, model::projectToJson (state.project())); r.failed())
        {
            toast.show (r.getErrorMessage());
            return;
        }
        projectFile = f;
        settings.set ("lastProject", f.getFullPathName());
        toast.show ("Saved " + f.getFileName());
    };
    if (! askForFile && projectFile != juce::File())
    {
        write (projectFile);
        return;
    }
    const auto start = projectFile != juce::File() ? projectFile : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Beatbench project.bbz");
    chooser = std::make_unique<juce::FileChooser> ("Save the project", start, "*.bbz");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [write] (const juce::FileChooser& fc)
    {
        if (fc.getResult() != juce::File())
            write (fc.getResult());
    });
}

void MainComponent::showProjectMenu()
{
    juce::PopupMenu m;
    m.addItem ("New empty project", [this]
    {
        // undoable: Ctrl+Z brings the old project back (B.restore)
        live.stop();
        state.restore (model::projectToJson (model::blank (16, static_cast<double> (settings.get ("newBpm")))));
        projectFile = juce::File();
        settings.set ("lastProject", juce::String());
        toast.show ("New empty project", [this] { undo (false); });
    });
    m.addItem ("Open...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a Beatbench project", projectFile != juce::File() ? projectFile.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                       "*.bbz;*.json;*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile())
                openProject (fc.getResult());
        });
    });
    m.addItem (projectFile != juce::File() ? "Save " + projectFile.getFileName() + "   (Ctrl+S)" : juce::String ("Save...   (Ctrl+S)"), [this] { saveProject (false); });
    m.addItem ("Save as...   (Ctrl+Shift+S)", [this] { saveProject (true); });
    m.addItem ("Export for the web app (.json)...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Save a web app project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Beatbench project.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            f = f.withFileExtension ("json");
            toast.show (f.replaceWithText (model::projectToJson (state.project())) ? "Saved " + f.getFileName() : "Could not save " + f.getFullPathName());
        });
    });
    m.addSeparator();
    // shell.js bkRender: the backups, newest first, each restorable
    juce::PopupMenu bk;
    const auto list = model::Backups (platform::getAppDataFile ("backups")).list();
    for (const auto& b : list)
        bk.addItem (b.time.formatted ("%d %b %Y, %H:%M") + "   " + juce::String (b.patterns) + " patterns, " + juce::String (b.channels) + " channels", [this, f = b.file]
        {
            model::ProjectFile pf;
            if (model::readProjectText (f.loadFileAsString(), pf).failed())
            {
                toast.show ("That backup could not be read");
                return;
            }
            live.stop();
            state.restore (model::projectToJson (pf.project));
            toast.show ("Backup restored. Ctrl+Z goes back to what you had.", [this] { undo (false); });
        });
    if (list.empty())
        bk.addItem ("No backups yet. The first one is made a few minutes after you start working.", false, false, nullptr);
    bk.addSeparator();
    bk.addItem ("Back up now", [this]
    {
        const bool ok = model::Backups (platform::getAppDataFile ("backups")).add (model::projectToJson (state.project()), static_cast<int> (settings.get ("bkKeep")), true);
        toast.show (ok ? "Backup saved." : "Could not save a backup.");
    });
    m.addSubMenu ("Backups", bk);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolbar));
}

void MainComponent::togglePlay()
{
    if (live.isPlaying())
        live.stop();
    else
        live.play();
    toolbar.setPlaying (live.isPlaying());
}

void MainComponent::edit (const std::function<void (juce::var&)>& change, bool gesture)
{
    // B.c1 / B.commit, the change, then everything that shows or plays the project follows
    if (gesture)
        state.beginGesture();
    else
        state.commit();
    change (state.project());
    state.changed();
    if (! gesture)
        state.endGesture();
}

void MainComponent::undo (bool redo)
{
    // B.undo / B.redo: a toast says what happened
    if (redo)
        toast.show (state.redo() ? "Redone" : "Nothing to redo");
    else
        toast.show (state.undo() ? "Undone" : "Nothing to undo");
}

void MainComponent::showSettings()
{
    settingsPanel.refresh();
    settingsPanel.setVisible (true);
    settingsPanel.toFront (true);
    settingsPanel.grabKeyboardFocus();
}

void MainComponent::applySetting (const juce::String& key)
{
    const bool all = key == "*";
    if (all || key == "accent")
        if (auto* lf = dynamic_cast<ui::BeatbenchLookAndFeel*> (&getLookAndFeel()))
        {
            lf->setAccent (juce::Colour::fromString ("ff" + settings.accentColour().substring (1)));
            sendLookAndFeelChange();
            repaint();
        }
    if (all || key == "tips")
    {
        // bar: the hint LCD; pop: tooltips; both: both (settings.js "Help on hover")
        const auto tips = settings.get ("tips").toString();
        toolbar.setHintsFromMouse (tips != "pop");
        if (tips == "bar")
            tooltips.reset();
        else if (tooltips == nullptr)
            tooltips = std::make_unique<juce::TooltipWindow> (this, 600);
    }
    if (all || key == "knob" || key == "wheelKnobs")
    {
        const auto speed = settings.get ("knob").toString();
        toolbar.setKnobOptions (speed == "slow" ? 400 : speed == "fast" ? 100 : 200, static_cast<bool> (settings.get ("wheelKnobs")));
    }
    if (all || key == "undo")
        state.setUndoLimit (static_cast<int> (settings.get ("undo")));
    if (all || key == "time")
        toolbar.setClockDisplay (settings.get ("time").toString() == "clock");
    static const juce::StringArray working { "accent", "tips", "knob", "wheelKnobs", "time", "undo", "lastProject", "expKbps", "expRate", "expTail", "bkEvery", "bkKeep", "newBpm" };
    if (! all && ! working.contains (key))
        toast.show ("Saved. It takes effect when its feature arrives.");
}

void MainComponent::showHelpMenu()
{
    juce::PopupMenu m;
    m.addItem ("Debug: audio device and sound A/B (F12)", [this] { showDebug(); });
    m.addItem ("Reset the window layout", [this] { workspace.layout().resetToDefaults(); workspace.resized(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolbar));
}

void MainComponent::showDebug()
{
    if (debugWindow == nullptr)
    {
        struct W final : juce::DocumentWindow
        {
            W() : juce::DocumentWindow ("Beatbench debug", bg0, juce::DocumentWindow::allButtons) {}
            void closeButtonPressed() override { setVisible (false); }
        };
        debugWindow = std::make_unique<W>();
        debugWindow->setUsingNativeTitleBar (true);
        debugWindow->setContentNonOwned (&debugView, true);
        debugWindow->setResizable (true, false);
        debugWindow->centreAroundComponent (this, debugWindow->getWidth(), debugWindow->getHeight());
    }
    debugWindow->setVisible (true);
    debugWindow->toFront (true);
}
} // namespace bb
