#include "app/MainComponent.h"

#include <algorithm>
#include <atomic>
#include <thread>

#include "model/PatternMix.h"

#include "platform/SaveLater.h"
#include "app/StartupMarks.h"
#include "assistant/Helper.h"
#include "assistant/HelperEdits.h"
#include "assistant/HelperGraph.h"
#include "graph/Compose.h"
#include "ui/LayerCache.h"

#include "engine/DemoVocal.h"
#include "engine/Instruments.h"
#include "model/Portamento.h"
#include "io/UpdateCheck.h"
#include "ui/SoundMenu.h"
#include "engine/PartPreview.h"
#include "model/Lookup.h"
#include "model/VocalPresets.h"

#include "engine/RenderOne.h"
#include "ui/AboutWindows.h"
#include "ui/PluginWindow.h"
#include "engine/SongRender.h"
#include "io/WavWriter.h"
#include "io/Mp3Writer.h"
#include "sampler/SampleStore.h"
#include "io/KitImport.h"
#include "vocals/TakeStore.h"
#include "vocals/VocalProcessor.h"
#include "sampler/SamplerVoice.h"
#include "sampler/SamplerTools.h"
#include "sampler/Stretch.h"
#include "midi/MidiFile.h"
#include "model/Sidechain.h"
#include "io/AudioImport.h"
#include "model/JsValue.h"
#include "model/Project.h"
#include "platform/AppPaths.h"
#include "platform/DrawNow.h"
#include "platform/ThreadTime.h"

namespace bb
{
namespace
{
juce::StringArray projectSids (const juce::var& S);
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

// --shot-scale 3: a self-test's picture of a window at three times its size (sharp enough for a video)
juce::Image shotOf (juce::Component& c)
{
    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
    const int i = args.indexOf ("--shot-scale");
    const float scale = i >= 0 && i + 1 < args.size() ? juce::jlimit (1.0f, 4.0f, args[i + 1].getFloatValue()) : 1.0f;
    return c.createComponentSnapshot (c.getLocalBounds(), true, scale);
}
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
    app::startupMark ("main component (members made)");
    // the self-tests never read or write your projects, samples or My sounds
    for (auto& arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
        if (arg.endsWith ("-selftest"))
            persist = false;
    const auto selfTestData = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-selftest-data");
    if (! persist)
    {
        selfTestData.deleteRecursively();
        settings.detach(); // (they read your settings but never write them)
    }
    workspace.persist = persist;
    addAndMakeVisible (toolbar);
    addAndMakeVisible (workspace);
    addChildComponent (browser);
    addChildComponent (assistant);
    browser.setProject (state.project());
    sampler::SampleStore::shared().setFolder (persist ? platform::getAppDataFile ("samples") : selfTestData.getChildFile ("samples"));
    vocals::TakeStore::shared().setFolder (persist ? platform::getAppDataFile ("takes") : selfTestData.getChildFile ("takes"));
    vocals::VocalProcessor::shared().onProcessed = [this] { live.setProject (state.project()); vocalView.repaint(); };
    vocals::VocalProcessor::shared().onStatus = [this] (const juce::String& s)
    {
        if (s.isNotEmpty())
            toolbar.setHint (s + "...");
        vocalView.setStatus (s.isNotEmpty() ? s + "..." : juce::String());
    };
    state.onChange = [this]
    {
        // the take being heard was deleted (or undone away): it stops
        if (playingTake.isNotEmpty() && ! js::truthy (model::take (state.project(), playingTake)))
        {
            if (engine.isClipPlaying (playingTakeClip))
                engine.fadeClip();
            playingTake.clear();
            playingTakeClip = nullptr;
        }
        modified = true;
        updateTitle();
        // a volume that can't be heard: say why, once for each time it is taken hold of
        if (const auto& id = state.movedVolume(); id.isNotEmpty() && ! volumeHinted && live.isPlaying())
        {
            volumeHinted = true;
            if (const auto why = model::whySilent (state.project(), model::channelOfStrip (id)); why.isNotEmpty())
                toast.show (why);
        }
        syncPlugins();
        syncArm();
        if (vocalRecording)
            updateMonitorFx(); // the track's voice may have changed
        // the samples this project plays, loaded here so the render thread never reads the disk
        if (auto* chans = js::get (state.project(), "channels").getArray())
            for (auto& c : *chans)
                if (js::get (c, "type").toString() == "sampler")
                {
                    const auto smp = js::get (c, "smp");
                    sampler::SampleStore::shared().find (js::get (smp, "sid").toString(), js::truthy (js::get (smp, "rev")));
                }
        engine::Instruments::shared().prepare (state.project()); // and the recorded instruments
        sampler::prepareStretches (state.project(), false); // fits to the tempo, made before they are needed
        liveMidi.setProject (state.project());
        vocals::VocalProcessor::shared().update (state.project());
        browser.setProject (state.project());
        live.setProject (state.project(), state.sameNotes());
        rack.refresh();
        roll.refresh();
        playlistWindow.refresh();
        mixerView.refresh();
        sidechainView.refresh();
        vocalView.refresh();
        samplerView.refresh();
        graphView.refresh();
        toolbar.setBpm (static_cast<double> (js::get (state.project(), "bpm")));
        toolbar.setSongMode (js::get (state.project(), "mode").toString() == "song");
        toolbar.setMaster (static_cast<double> (js::get (state.project(), "master")));
        autosaveDue = juce::Time::getMillisecondCounterHiRes() + 400;
    };
    engine.setLivePlayer (&live);
    workspace.window ("rack").setContent (&rack);
    workspace.window ("roll").setContent (&roll);
    workspace.window ("list").setContent (&playlistWindow);
    workspace.window ("mix").setContent (&mixerScroll);
    workspace.window ("smp").setContent (&samplerView);
    workspace.window ("sc").setContent (&sidechainView);
    workspace.window ("voc").setContent (&vocalView);
    workspace.window ("graph").setContent (&graphView);
    // (the other windows do this themselves, with their playheads on top: a window dragged past them doesn't draw them again)
    for (auto* view : std::initializer_list<juce::Component*> { &samplerView, &vocalView, &graphView })
        ui::LayerCache::on (*view);
    vocalView.onRecord = [this] (const juce::String& id) { toggleVocalRecord (id); };
    vocalView.getSetting = [this] (const juce::String& k) { return settings.get (k); };
    vocalView.micChoices = [this]
    {
        auto* d = deviceManager.getCurrentAudioDevice();
        return std::make_pair (d != nullptr ? d->getName() : juce::String ("the audio device"), micNames());
    };
    vocalView.micProblem = [this] { return settings.get ("recInput").toString().isNotEmpty() && mic == nullptr ? micError : juce::String(); };
    vocalView.setSetting = [this] (const juce::String& k, const juce::var& v) { settings.set (k, v); };
    vocalView.isRecording = [this] { return vocalRecording; };
    vocalView.inputLevel = [this] { return engine.getInputPeak(); };
    vocalView.onToast = [this] (const juce::String& m, std::function<void()> u) { toast.show (m, std::move (u)); };
    vocalView.onHoldOriginal = [this] (bool on) { vocals::VocalProcessor::shared().bypass = on; live.setProject (state.project()); };
    vocalView.cleanInfo = [] (const juce::String& id)
    {
        const auto i = vocals::VocalProcessor::shared().info (id);
        if (! i)
            return juce::String ("Listening...");
        return i->clean.db < -90 ? juce::String ("No background noise to speak of")
                                 : "Background noise at " + juce::String (i->clean.db, 0) + " dB, learned from the " + i->clean.src + (i->clean.hum > 0 ? ", " + juce::String (i->clean.hum, 0) + " Hz hum removed" : juce::String());
    };
    vocalView.onPlayTake = [this] (const juce::String& id)
    {
        // pressed again while it plays: it stops (the button shows Stop meanwhile)
        if (id == playingTake && engine.isClipPlaying (playingTakeClip))
        {
            engine.fadeClip();
            playingTake.clear();
            playingTakeClip = nullptr;
            vocalView.updateTakeButtons();
            return;
        }
        const auto a = vocals::VocalProcessor::shared().audioFor (id);
        if (a == nullptr)
            return;
        // the take as it is now (processed), resampled to the device
        auto clip = std::make_shared<AudioEngine::Clip>();
        const double ratio = a->sampleRate / std::max (1.0, engine.getSampleRate());
        const auto n = static_cast<size_t> (a->raw.size() / ratio);
        clip->left.resize (n);
        clip->right.resize (n);
        for (size_t i = 0; i < n; ++i)
        {
            const double p = i * ratio;
            const auto k = std::min (a->raw.size() - 1, static_cast<size_t> (p));
            clip->left[i] = a->raw[k];
            clip->right[i] = a->right.size() > k ? a->right[k] : a->raw[k];
        }
        playingTake = id;
        playingTakeClip = clip.get();
        engine.playClip (std::move (clip));
        vocalView.updateTakeButtons();
    };
    vocalView.isTakePlaying = [this] (const juce::String& id) { return id == playingTake && engine.isClipPlaying (playingTakeClip); };
    vocalView.onDemo = [this] (const juce::String& chId)
    {
        // B.demoVocal: on the track shown (or a new one)
        const auto id = addTake (engine::demoVocal (state.project(), 44100), 44100, chId, {}, "Demo vocal (synth)");
        if (! workspace.layout().win ("voc").open)
            workspace.toggle ("voc");
        vocalView.showTake (js::get (model::take (state.project(), id), "ch").toString(), id);
        toast.show (juce::String ("Demo vocal added") + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "try the presets on it", [this] { undo (false); });
    };
    vocalView.onAiVocal = [this] { aiVocal(); };
    browser.onAiVocal = [this] { aiVocal(); };
    vocalView.onImport = [this] (const juce::String& chId)
    {
        chooser = std::make_unique<juce::FileChooser> ("Import a vocal", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.mp3;*.m4a;*.ogg;*.flac;*.aif;*.aiff");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, chId] (const juce::FileChooser& fc)
        {
            io::DecodedAudio d;
            if (! fc.getResult().existsAsFile() || io::decodeAudioFile (fc.getResult(), d, 600).failed())
            {
                if (fc.getResult().existsAsFile())
                    toast.show ("That file couldn't be read as audio (or it is over 10 minutes)");
                return;
            }
            std::vector<float> mono (d.channels[0].size(), 0.0f);
            for (auto& c : d.channels)
                for (size_t i = 0; i < mono.size(); ++i)
                    mono[i] += c[i] / static_cast<float> (d.channels.size());
            const auto name = addTake (std::move (mono), d.sampleRate, chId, {}, fc.getResult().getFileNameWithoutExtension().substring (0, 40));
            toast.show (name + " imported", [this] { undo (false); });
        });
    };
    sidechainView.onBypass = [this] (bool on) { live.setSidechainBypass (on); };
    sidechainView.onPreview = [this] (bool on) { live.setAscPreview (on && ! live.isPlaying()); };
    sidechainView.isPreviewing = [this] { return live.ascPreviewing(); };
    sidechainView.live = [this]
    {
        const auto n = live.ascNow();
        ui::SidechainView::Live L;
        L.valid = n.valid;
        L.phase = n.phase;
        L.lvl = n.lvl;
        // the rhythm grid's step: the preview's, or the song's sixteenth while it plays
        L.step = n.step >= 0 ? n.step : live.isPlaying() ? static_cast<int> (std::floor (live.currentStep())) % 16 : -1;
        return L;
    };
    sidechainView.onToast = [this] (const juce::String& t) { toast.show (t); };
    sidechainView.onListen = [this] { runAutopilot(); };
    sidechainView.onSongDepth = [this]
    {
        auto copy = js::deepCopy (state.project());
        bool ok = false;
        const auto msg = sidechain::songDepth (copy, ok);
        if (ok)
            state.restore (model::projectToJson (copy));
        toast.show (msg, ok ? std::function<void()> ([this] { undo (false); }) : std::function<void()>());
    };
    samplerView.onPlay = [this] (const juce::var& ch, std::optional<double> pitch, double dur, const sampler::NoteOptions& o, double skip) -> std::optional<sampler::NoteInfo>
    {
        sampler::NoteInfo info;
        auto [l, r] = sampler::renderNote (ch, pitch, dur, .85, engine.getSampleRate(), static_cast<double> (js::get (state.project(), "bpm")), o,
                                           sampler::SampleStore::shared(), &info);
        if (l.empty())
            return std::nullopt;
        auto clip = std::make_shared<AudioEngine::Clip>();
        const float vol = static_cast<float> (js::toNumber (ch, "vol"));
        clip->left = std::move (l);
        clip->right = std::move (r);
        for (auto* x : { &clip->left, &clip->right })
            for (auto& v : *x)
                v *= vol;
        if (skip > 0)
        {
            // a setting changed while it played: the changed sound takes over at the same place
            const auto n = std::min (clip->left.size() - 1, static_cast<size_t> (skip * engine.getSampleRate()));
            for (auto* x : { &clip->left, &clip->right })
                x->erase (x->begin(), x->begin() + static_cast<std::ptrdiff_t> (n));
            clip->joins = true;
        }
        engine.playClip (std::move (clip));
        return info;
    };
    samplerView.onStop = [this] { engine.fadeClip(); };
    samplerView.playedSeconds = [this] { return engine.clipPlayed() / std::max (1.0, engine.getSampleRate()); };
    samplerView.isNotePlaying = [this] { return engine.isClipPlaying(); };
    samplerView.isSongPlaying = [this] { return live.isPlaying(); };
    samplerView.onKey = [this] (const juce::String& chId, int pitch, bool down)
    {
        // as a MIDI key plays it: through the channel's effects, and it lets go the way the channel does
        if (down)
        {
            const auto ch = model::chan (state.project(), chId);
            bool heard = js::truthy (ch) && ! js::truthy (js::get (ch, "mute"));
            for (auto& c : *js::get (state.project(), "channels").getArray())
                heard = heard && (! js::truthy (js::get (c, "solo")) || js::truthy (js::get (ch, "solo")));
            if (! heard)
                return false;
            engine.fadeClip();
        }
        engine::LivePlayer::LiveEvent e;
        e.type = down ? engine::LivePlayer::LiveEvent::noteOn : engine::LivePlayer::LiveEvent::noteOff;
        chId.copyToUTF8 (e.channel, sizeof (e.channel));
        e.note = pitch;
        e.velocity = .85f;
        e.key = 0x53000000u | static_cast<juce::uint32> (pitch); // (no MIDI key has this number)
        live.live (e);
        return true;
    };
    samplerView.onSaved = [this] (const juce::String&)
    {
        if (! workspace.layout().win ("rack").open)
            workspace.toggle ("rack");
        workspace.show ("smp");
    };
    samplerView.onSetting = [this] (const juce::String& key, bool on) { settings.set (key, on); };
    samplerView.onNewSampler = [this]
    {
        addSampler ({}, {});
        samplerView.showChannel (js::get (state.project(), "sel").toString());
    };
    samplerView.onLoadFile = [this] (const juce::String& chId)
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sound into the sampler", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                       "*.wav;*.mp3;*.m4a;*.mp4;*.aac;*.ogg;*.oga;*.opus;*.flac;*.aif;*.aiff;*.caf;*.wma;*.webm");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this, chId] (const juce::FileChooser& fc)
        {
            if (! fc.getResults().isEmpty())
                importFiles (fc.getResults(), {}, true, chId);
        });
    };
    samplerView.onBounce = [this] (const juce::String& chId) { bounceInto (chId); };
    samplerView.onDropLib = [this] (const juce::StringArray& ids, const juce::String& chId) { dropLibItems (ids, chId); };
    samplerView.onDropSound = [this] (const juce::String& snd, const juce::String& chId) { bounceSoundInto (snd, chId); };
    rack.onDropLib = [this] (const juce::StringArray& ids, const juce::String& chId) { dropLibItems (ids, chId); };
    rack.onShowPlugin = [this] (const juce::String& chId) { showPluginWindow (chId); };
    rack.onOpenVocal = [this] (const juce::String& id)
    {
        workspace.show ("voc");
        vocalView.showTake (id, {});
    };
    rack.onArmChanged = [this] { syncArm(); };
    rack.onOpenRoll = [this] (const juce::String&) { workspace.show ("roll"); };
    rack.onOpenMixer = [this] (const juce::String& chId)
    {
        workspace.show ("mix");
        mixerView.select (chId);
    };
    mixerView.onAddEffect = [this] (const juce::String& strip, juce::Rectangle<int> near) { addEffectMenu (strip, near); };
    mixerView.onEffectMenu = [this] (const juce::String& strip, const juce::String& uid, juce::Rectangle<int> near) { effectMenu (strip, uid, near); };
    mixerView.onOpenEffect = [this] (const juce::String& uid) { showEffectWindow (uid); };
    mixerView.onEffectScope = [this] (const juce::String& uid, juce::Rectangle<int> near) { changeEffectPlaces (uid, near); };
    mixerView.onRemoveEffect = [this] (const juce::String& strip, const juce::String& uid) { removeEffect (strip, uid); };
    mixerView.effectHere = [this] (const juce::String& uid) { return fxSlots.count (uid) != 0; };
    rack.onEffects = [this] (const juce::String& chId)
    {
        workspace.show ("mix"); // the sound's strip, with its plug-ins listed under it
        mixerView.select (chId);
    };
    rack.onSyncPlugins = [this] { syncPluginStates(); };
    mixerView.onOwnMix = [this] (const juce::String& chId, bool own) { giveOwnMix (chId, own); };
    rack.extendChannelMenu = [this] (juce::PopupMenu& m, const juce::String& chId)
    {
        if (auto* p = pluginFor (chId, "inst"))
        {
            juce::PopupMenu learn;
            paramMenu (learn, *p, [this, chId] (int k, const juce::String& n, float) { learnPluginParam (chId, "inst", k, n); });
            m.addSubMenu ("MIDI learn a parameter", learn);
        }
    };
    playlistWindow.extendAutoMenu = [this] (juce::PopupMenu& m, const juce::String& chId)
    {
        // the plug-ins' parameters: the selected channel's instrument and effects, and the master's effects
        const auto lanes = [this] (juce::PopupMenu& into, const juce::String& strip, const juce::String& slot)
        {
            if (auto* p = pluginFor (strip, slot))
                paramMenu (into, *p, [this, strip, slot] (int k, const juce::String& n, float v) { addPluginLane (strip, slot, k, n, v); });
        };
        bool any = false;
        const auto sep = [&] { if (! any) m.addSeparator(); any = true; };
        const auto ch = model::chan (state.project(), chId);
        if (js::get (ch, "type").toString() == "vst3" && pluginFor (chId, "inst") != nullptr)
        {
            juce::PopupMenu sub;
            lanes (sub, chId, "inst");
            sep();
            m.addSubMenu (js::get (ch, "name").toString() + ": the plug-in", sub);
        }
        for (auto& [strip, list] : std::vector<std::pair<juce::String, juce::var>> { { model::stripIn (state.project(), chId), js::get (model::mixOf (state.project(), model::stripIn (state.project(), chId)), "fx") }, { "g", js::get (state.project(), "masterFx") } })
            if (auto* a = list.getArray())
                for (auto& slot : *a)
                {
                    const auto uid = js::get (slot, "uid").toString();
                    if (pluginFor (strip, uid) == nullptr)
                        continue;
                    juce::PopupMenu sub;
                    lanes (sub, strip, uid);
                    sep();
                    m.addSubMenu (model::stripName (state.project(), strip) + " effect: " + js::get (slot, "name").toString(), sub);
                }
    };
    rack.extendAddMenu = [this] (juce::PopupMenu& m)
    {
        m.addItem ("AI vocal (type the words)...", [this] { aiVocal(); });
        // the VST3 instruments found (Settings > Plug-ins scans for them)
        juce::PopupMenu sub;
        auto ins = pluginCatalog->instruments();
        std::sort (ins.begin(), ins.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
        for (auto& d : ins)
            sub.addItem (d.name + (d.manufacturerName.isNotEmpty() ? "  (" + d.manufacturerName + ")" : juce::String()),
                         [this, id = d.createIdentifierString()] { addPluginChannel (id); });
        if (! ins.empty())
            sub.addSeparator();
        sub.addItem ("Find free plug-ins...", [this] { freePlugins(); });
        sub.addItem (ins.empty() ? "Scan for plug-ins..." : "Plug-in settings...", [this] { settingsPanel.showSection ("plug"); settingsPanel.setVisible (true); settingsPanel.toFront (true); });
        m.addSeparator();
        m.addSubMenu ("Plug-ins", sub);
    };
    samplerView.onToast = [this] (const juce::String& m, std::function<void()> undoIt) { toast.show (m, undoIt != nullptr ? std::move (undoIt) : std::function<void()> ([this] { undo (false); })); };
    samplerView.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    samplerView.onOpenRoll = [this] { if (! workspace.layout().win ("roll").open) workspace.toggle ("roll"); };
    rack.onOpenSampler = [this] (const juce::String& id)
    {
        samplerView.showChannel (id);
        workspace.show ("smp");
    };
    rack.onSampleChannel = [this] (const juce::String& id) { sampleChannel (id); };
    mixerView.masterLevel = [this] { return meterLevel; };
    mixerView.meterOf = [this] (const juce::String& id) { return live.takeMeter (id); };
    mixerView.setTap = [this] (const juce::String& id) { live.setTap (id); };
    mixerView.readTap = [this] (float* d, int n) { return live.readTap (d, n); };
    mixerView.onToast = [this] (const juce::String& t) { toast.show (t); };
    mixerView.onLearn = [this] (const juce::String& t) { midiLearnMenu (t); };
    mixerView.onFinish = [this] { finishSong(); };
    mixerView.onOpenSidechain = [this] { if (! workspace.layout().win ("sc").open) workspace.toggle ("sc"); };
    mixerView.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    mixerView.onOpenVocal = [this] (const juce::String& id)
    {
        if (! workspace.layout().win ("voc").open)
            workspace.toggle ("voc");
        vocalView.showTake (id, {});
    };
    mixerView.userAscPresets = [this] { auto* a = settings.get ("ascPresets").getArray(); return a != nullptr ? *a : juce::Array<juce::var>(); };
    playlist.playheadStep = [this] { return live.isPlaying() ? heardStep() : -1.0; };
    playlist.onHold = [this] { live.hold(); };
    playlist.onSeek = [this] (double step) { live.seek (step); };
    playlist.isRecording = [this] { return recording || vocalRecording; };
    playlist.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    playlist.onToast = [this] (const juce::String& t) { toast.show (t); };
    playlist.onOpenClip = [this] (const juce::var& k)
    {
        if (js::truthy (js::get (k, "a")))
        {
            const auto t = model::take (state.project(), js::get (k, "a").toString());
            if (! js::truthy (t))
                return;
            workspace.show ("voc");
            vocalView.showTake (js::get (t, "ch").toString(), js::get (k, "a").toString());
            return;
        }
        workspace.show ("rack");
    };
    playlist.onPickTake = [this] (const juce::String& takeId)
    {
        // a vocal clip's take becomes the one the vocal studio shows (list.js pickClip)
        const auto t = model::take (state.project(), takeId);
        if (js::truthy (t))
            vocalView.showTake (js::get (t, "ch").toString(), takeId);
    };
    playlistWindow.onToast = [this] (const juce::String& t) { toast.show (t); };
    playlistWindow.onNewPattern = [this] { rack.newPatternFromOutside(); };
    playlistWindow.onEditPattern = [this] { rack.renamePatternFromOutside(); };
    playlistWindow.onPatternMenu = [this] { rack.patternMenu (js::get (state.project(), "cur").toString()); };
    browser.onPatternMenu = [this] (const juce::String& id) { rack.patternMenu (id); };
    rack.onShowRack = [this] { workspace.show ("rack"); };
    roll.onAudition = [this] (const juce::var& ch, int pitch)
    {
        const auto type = js::get (ch, "type").toString();
        if (type == "sampler" && ! live.isPlaying() && static_cast<bool> (settings.get ("audition")))
            auditionSampler (ch, pitch);
        else if (! live.isPlaying() && static_cast<bool> (settings.get ("audition")) && type != "vocal")
            previewSound (type, pitch + (js::truthy (js::get (ch, "tune")) ? static_cast<double> (js::get (ch, "tune")) : 0.0));
    };
    roll.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    roll.onToast = [this] (const juce::String& t) { toast.show (t); };
    roll.onSeek = [this] (double step) { live.seek (step); };
    roll.onImportMidi = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Import MIDI notes into this channel", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi;*.kar;*.rmi;*.smf");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile())
                openMidi (fc.getResult(), true);
        });
    };
    rack.onAudition = [this] (const juce::var& ch)
    {
        // A.audition: hear the channel (not while playing, and only if "Play sounds while editing" is on)
        const auto type = js::get (ch, "type").toString();
        if (live.isPlaying() || ! static_cast<bool> (settings.get ("audition")) || type == "vocal")
            return;
        if (type == "sampler")
            auditionSampler (ch);
        else
            previewSound (type);
    };
    rack.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    rack.onToast = [this] (const juce::String& t) { toast.show (t, [this] { undo (false); }); };
    rack.onNote = [this] (const juce::String& t) { toast.show (t); };
    state.changed(); // show the project's tempo, mode and master; the player gets it
    toolbar.setBpm (static_cast<double> (js::get (state.project(), "bpm")));
    toolbar.onPlay = [this] { togglePlay(); };
    toolbar.onProject = [this] { showProjectMenu(); };
    toolbar.onExport = [this] { showExportMenu(); };
    toolbar.onStop = [this]
    {
        stopPreview();
        graphView.stop();
        live.stop();
        toolbar.setPlaying (false);
        toolbar.setPosition ("1:1:1");
        if (recording)
            toggleRecord();
    };
    toolbar.onRecord = [this] { toggleRecord(); };
    toolbar.onMidi = [this] { showMidiPanel(); };
    toolbar.onMetronome = [this]
    {
        const bool on = ! static_cast<bool> (settings.get ("metro"));
        settings.set ("metro", on);
        toast.show (on ? "Metronome on" : "Metronome off");
    };
    toolbar.onTempo = [this] (double bpm) { edit ([bpm] (juce::var& S) { js::set (S, "bpm", bpm); }, true); };
    toolbar.onMode = [this] (bool song) { edit ([song] (juce::var& S) { js::set (S, "mode", song ? "song" : "pattern"); }); };
    toolbar.onMaster = [this] (double v)
    {
        state.beginGesture();
        js::set (state.project(), "master", v);
        state.soundChanged();
    };
    toolbar.onUndo = [this] { undo (false); };
    toolbar.onRedo = [this] { undo (true); };
    browser.onPreview = [this] (const juce::String& id) { previewSound (id); };
    browser.isPreviewing = [this] { return engine.isClipPlaying (previewClip); };
    browser.onStopPreview = [this] { stopPreview(); };
    app::startupMark ("before library");
    library.load ((persist ? platform::getAppDataFile ("library") : selfTestData.getChildFile ("library")).getChildFile ("index.json"));
    pluginCatalog = std::make_shared<plugins::Catalog> (persist ? platform::getAppDataFile ("plugins.xml") : selfTestData.getChildFile ("plugins.xml"));
    // (--frames-selftest --plugin-windows <a copy of plugins.xml>: with the project's own effects)
    if (const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray(); ! persist && args.contains ("--plugin-windows"))
        pluginCatalog = std::make_shared<plugins::Catalog> (juce::File (args[args.indexOf ("--plugin-windows") + 1].unquoted()));
    pluginInstaller = std::make_unique<ui::PluginInstaller> (persist ? io::pluginInstallFolder() : selfTestData.getChildFile ("VST3"),
                                                             persist ? platform::getAppDataFile ("installed-plugins.json") : selfTestData.getChildFile ("installed-plugins.json"));
    pluginInstaller->onInstalled = [this] (const juce::String& name)
    {
        toast.show (name + " is installed");
        if (persist) // (a self-test never loads one)
            scanPlugins (false);
    };
    pluginCatalog->load();
    app::startupMark ("library and plug-in list");
    library.onChange = [this] { browser.refresh(); };
    browser.setLibrary (&library);
    battle.load (persist ? platform::getAppDataFile ("battle") : selfTestData.getChildFile ("battle"));
    battle.onChange = [this] { browser.refresh(); };
    downloads = persist ? platform::getDownloadsDir() : selfTestData.getChildFile ("Downloads");
    browser.setBattle (&battle);
    browser.onBattleStart = [this] { startBattle (persist); };
    browser.onBattleImport = [this] { chooseKit(); };
    browser.onBattleFinish = [this] { finishBattle(); };
    browser.onBattleAdd = [this] (const juce::StringArray& ids) { addBattleSounds (ids); };
    browser.onBattleKeep = [this] (const juce::StringArray& ids) { keepBattleSounds (ids); };
    browser.onLibPreview = [this] (const juce::String& sid)
    {
        if (static_cast<bool> (settings.get ("smpPreview")))
            previewSample (sid);
    };
    browser.onAddSampler = [this] (const juce::String& sid, const juce::String& name) { addSampler (sid, name); };
    browser.onLibImport = [this] (const juce::String& folder) { chooseImport (folder); };
    browser.onLibBackup = [this] { backUpLibrary(); };
    browser.onLibRestore = [this] { restoreLibrary(); };
    browser.onToast = [this] (const juce::String& m, std::function<void()> undoIt) { toast.show (m, std::move (undoIt)); };
    browser.onSelectPattern = [this] (const juce::String& id)
    {
        // B.selectPattern: not an undo step
        js::set (state.project(), "cur", id);
        state.changed();
    };
    browser.onRenamePattern = [this] (const juce::String& id)
    {
        const auto p = model::pat (state.project(), id);
        if (! js::truthy (p))
            return;
        auto* w = new juce::AlertWindow ("Rename pattern", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", js::get (p, "name").toString());
        w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim().substring (0, 40);
            if (r == 1 && name.isNotEmpty())
                edit ([id, name] (juce::var& S) { js::set (model::pat (S, id), "name", name); });
        }), true);
    };
    browser.onGroove = [this] (int i)
    {
        const auto& gs = model::SoundCatalog::builtInGrooves();
        if (i < 0 || i >= static_cast<int> (gs.size()))
            return;
        const auto& gr = gs[static_cast<size_t> (i)];
        edit ([&gr] (juce::var& S) { model::applyGroove (S, gr); });
        if (! workspace.layout().win ("rack").open)
            workspace.toggle ("rack");
        toast.show (gr.name + " added as a new pattern" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (gr.bpm, 0) + " BPM", [this] { undo (false); });
    };
    browser.onHint = [this] (const juce::String& t) { toolbar.setHint (t); };
    browser.onOpenCategoriesChanged = [this] { saveUiState(); };
    browser.onSoundNatureChanged = [this] { saveUiState(); };
    assistant.onClose = [this] { setSidePanels (showBrowser, false); };
    {
        // the side panels' state (shell.js B.L.sb / B.L.sa, B.L.bopen); first run: both open
        const auto ui = persist ? juce::JSON::parse (platform::getAppDataFile ("ui.json")) : juce::var();
        if (ui.isObject())
        {
            showBrowser = ui["browser"];
            showAssistant = ui["assistant"];
            juce::StringArray cats;
            if (auto* a = ui["openCategories"].getArray())
                for (auto& c : *a)
                    cats.add (c.toString());
            browser.setOpenCategories (cats);
            const auto nature = ui["sounds"].toString();
            browser.setSoundNature (nature == "synthetic" ? model::SoundNature::synthetic : nature == "organic" ? model::SoundNature::organic : model::SoundNature::all);
        }
        browser.setVisible (showBrowser);
        assistant.setVisible (showAssistant);
    }
    toolbar.setHint ("Beatbench native: hover over anything to see what it does");
    // shell.js HINTS: the front window's guide when nothing under the mouse has a hint of its own
    toolbar.defaultHint = [this]
    {
        static const std::map<juce::String, juce::String> guides {
            { "rack", "Channel rack: click squares to add steps, scroll over a lit step for velocity. Ctrl-click names to select several. Drag any window edge to resize." },
            { "roll", "Piano roll: middle-drag moves the view, Ctrl + scroll zooms, Alt + scroll makes notes taller. Ctrl-drag selects, Shift-drag copies." },
            { "list", "Playlist: middle-drag moves the view, Ctrl + scroll zooms, Alt + scroll makes tracks taller, F fits the song. Ctrl-drag selects clips." },
            { "mix", "Mixer: drag faders and knobs (double-click resets). Click a strip to edit its EQ and effects." },
            { "voc", "Vocal studio: record (noise cancel cleans the take) or import one, then pick a preset or tweak the tabs. Drag notes in the pitch graph to fix them." },
            { "sc", "Sidechain: drag the points to shape the dip, double-click to add a point, right-click to remove it. Shift snaps to the grid." },
            { "smp", "Sampler: drag Start, End, the fade dots and the loop handles; drag across the wave to pick the part that plays. Enter plays." },
            { "graph", "Graph: every line is an equation, its curve is the sound. Up is higher, a gap is silence. Enter plays, and you can type while it does." } };
        const auto& L = workspace.layout();
        if (const auto it = guides.find (L.front()); it != guides.end() && L.win (L.front()).open)
            return it->second;
        return juce::String ("Beatbench: press Space to play, or hover over anything to see what it does");
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &rack, &playlist, &roll, &mixerView, &browser, &samplerView })
        c->getProperties().set ("ownHints", true);
    // middle-drag: these move themselves; any other scrolling panel is moved by viewportPan
    for (juce::Component* c : std::initializer_list<juce::Component*> { &rack, &playlist, &roll, &mixerView, &browser })
        c->getProperties().set ("ownPan", true);
    juce::Desktop::getInstance().addGlobalMouseListener (&viewportPan);
    workspace.layout().innerEdges["list"] = 1 + ui::Playlist::TLW; // windows snap to the playlist's track list
    toolbar.onSettings = [this] { showSettings(); };
    addChildComponent (settingsPanel);
    addChildComponent (soundPicker);
    soundPicker.host.library = &library;
    soundPicker.host.preview = [this] (const juce::String& id) { previewSound (id); };
    soundPicker.host.previewMine = [this] (const juce::String& sid) { previewSample (sid); };
    soundPicker.host.isPreviewing = [this] { return engine.isClipPlaying (previewClip); };
    soundPicker.host.isPlaying = [this] { return live.isPlaying(); };
    soundPicker.host.stopPreview = [this] { stopPreview(); };
    soundPicker.host.togglePlay = [this] { togglePlay(); };
    soundPicker.host.onClosed = [this] { grabKeyboardFocus(); };
    rack.onPickSound = [this] (ui::SoundPicker::Request r) { soundPicker.open (std::move (r)); };
    addChildComponent (toast);
    addChildComponent (lessonPanel);
    addChildComponent (tour);
    wireAssistant();
    settingsPanel.onClose = [this] { settingsPanel.setVisible (false); grabKeyboardFocus(); };
    settingsPanel.onAudioSettings = [this] { showAudioSettings(); };
    settingsPanel.onCheckUpdates = [this] { checkForUpdates (true); };
    settingsPanel.pluginHost.catalog = pluginCatalog.get();
    settingsPanel.pluginHost.scan = [this] (bool full) { scanPlugins (full); };
    settingsPanel.pluginHost.findFree = [this] { freePlugins(); };
    settingsPanel.pluginHost.scanning = [this] { return pluginScanning.load(); };
    settingsPanel.pluginHost.status = [this] { return pluginScanStatus; };
    addChildComponent (midiDialog);
    addChildComponent (midiPanel);
    midiPanel.onClose = [this] { midiPanel.setVisible (false); grabKeyboardFocus(); };
    midiPanel.onRoutes = [this] (const std::vector<midi::Route>& r) { edit ([&r] (juce::var& S) { midi::setRoutes (S, r); }); };
    midiPanel.onDevices = [this] (const juce::StringArray& off)
    {
        juce::Array<juce::var> a;
        for (auto& x : off)
            a.add (x);
        settings.set ("midiOff", a);
        liveMidi.setDisabled (off);
        midiPanel.refresh (liveMidi.devices(), state.project());
    };
    midiPanel.onQuantize = [this] (double q) { settings.set ("midiRecQ", q); };
    midiPanel.onPanic = [this] { liveMidi.panic(); toast.show ("Every MIDI note is off"); };
    midiDialog.onClose = [this] { midiDialog.setVisible (false); grabKeyboardFocus(); };
    midiDialog.onToast = [this] (const juce::String& t) { toast.show (t); };
    midiDialog.onStopListen = [this]
    {
        partListenAlive->store (++partListen); // a render still under way stops
        engine.stopClip();
    };
    midiDialog.onListen = [this] (size_t part, const midi::Preview& v)
    {
        // A.previewPart: rendered off the message thread, then played as a clip
        std::vector<engine::PartVoice> voices;
        for (auto& pv : v.voices)
        {
            engine::PartVoice ev { pv.type, {} };
            for (auto& n : pv.notes)
                ev.notes.push_back ({ n.t, n.p, n.d, n.v, n.b });
            voices.push_back (std::move (ev));
        }
        const int gen = ++partListen;
        partListenAlive->store (gen);
        const double sr = engine.getSampleRate() > 0 ? engine.getSampleRate() : 48000;
        const double seconds = v.secs + 2.5;
        juce::Component::SafePointer<MainComponent> self (this);
        // it plays while it renders (about 5x faster than it plays): from the first 0.2 s on
        auto clip = std::make_shared<AudioEngine::Clip>();
        const auto len = static_cast<size_t> (std::ceil (seconds * sr / 128) * 128);
        clip->left.assign (len, 0.0f);
        clip->right.assign (len, 0.0f);
        clip->ready = 0;
        juce::Thread::launch ([self, voices = std::move (voices), S = js::deepCopy (state.project()), sr, gen, part, clip, alive = partListenAlive]
        {
            bool started = false;
            engine::renderPartInto (voices, S, sr, clip->left, clip->right, [&] (size_t done)
            {
                clip->ready.store (done, std::memory_order_release);
                if (! started && (done >= static_cast<size_t> (sr * .2) || done >= clip->left.size()))
                {
                    started = true;
                    juce::MessageManager::callAsync ([self, clip, gen, part]
                    {
                        if (self == nullptr || gen != self->partListen.load())
                            return;
                        self->engine.playClip (clip);
                        self->midiDialog.listening (part);
                    });
                }
                return alive->load() == gen; // Stop, another part or closing ends it
            });
        });
    };
    midiDialog.onImport = [this] (const midi::File& m, const std::vector<midi::Part>& parts, const midi::Options& o)
    {
        // the import on a copy, then into the project as one undo step
        auto copy = js::deepCopy (state.project());
        const auto r = midi::import (copy, m, parts, o);
        if (r.err.isNotEmpty())
        {
            toast.show (r.err);
            return;
        }
        midiDialog.setVisible (false);
        live.stop();
        state.restore (model::projectToJson (copy));
        const auto ddot = juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        if (o.mode == "channel")
        {
            if (! workspace.layout().win ("roll").open)
                workspace.toggle ("roll");
            toast.show (juce::String (r.notes) + (r.notes == 1 ? " note" : " notes") + " into " + js::get (model::chan (state.project(), o.ch), "name").toString()
                            + (r.grew > 0 ? ddot + r.pattern + " is now " + juce::String (r.grew / 16) + " bars long" : juce::String())
                            + (r.cut ? ddot + "the file is longer than 16 bars, so the rest was left out" : "") + (r.bpm ? ddot + juce::String (*r.bpm) + " BPM" : juce::String()),
                        [this] { undo (false); });
            return;
        }
        const auto win = r.placed ? "list" : "rack";
        if (! workspace.layout().win (win).open)
            workspace.toggle (win);
        toast.show (o.name.upToLastOccurrenceOf (".", false, false) + ": " + juce::String (r.patterns) + (r.patterns == 1 ? " pattern" : " patterns")
                        + (r.sections > 1 ? " (" + juce::String (r.sections) + " sections of " + juce::String (r.len / 16) + (r.len == 16 ? " bar)" : " bars)") : juce::String())
                        + ", " + juce::String (r.channels) + (r.channels == 1 ? " new channel" : " new channels") + (r.placed ? ", arranged from bar " + juce::String (r.at) : juce::String())
                        + (r.bpm ? ddot + juce::String (*r.bpm) + " BPM" : juce::String()) + (r.key.isNotEmpty() ? ddot + r.key : juce::String()),
                    [this] { undo (false); });
    };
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

    // a look for a newer version, only with the setting on (it is off until the user turns it on)
    if (persist && static_cast<bool> (settings.get ("updates")))
        juce::Timer::callAfterDelay (4000, [self = juce::Component::SafePointer<MainComponent> (this)] { if (self != nullptr) self->checkForUpdates (false); });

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
                                  + "\nstep heard: " + juce::String (self->live.currentStep(), 2) + "\nrender-ahead: " + juce::String (self->live.aheadTime() * 1000, 1)
                                  + " ms\nshort blocks: " + juce::String (self->live.underruns()) + "\n"
                                  + [self] { const auto [avg, peak] = self->live.takeLoad(); return "engine load: " + juce::String (juce::roundToInt (avg * 100)) + "% average, " + juce::String (juce::roundToInt (peak * 100)) + "% peak\n"; }();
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
            {
                // a picture of the roll with its notes (design checks): beatbench-roll.png
                auto* frame = self->roll.getParentComponent();
                juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-roll.png"));
                o.setPosition (0);
                o.truncate();
                juce::PNGImageFormat().writeImageToStream (frame != nullptr ? shotOf (*frame) : shotOf (self->roll), o);
            }
            {
                // Glide on, with a grace note over a held one: beatbench-roll-glide.png (roll) and -rack.png (its knob)
                auto ch = model::chan (self->state.project(), chId);
                auto cell = js::get (js::get (model::pat (self->state.project(), patId), "data"), chId);
                const auto kept = js::get (cell, "notes");
                const auto nt = [] (int p, double s, double l) { return js::obj ({ { "p", p }, { "s", s }, { "l", l }, { "v", .8 } }); };
                js::set (cell, "notes", juce::Array<juce::var> { nt (48, 0, 4), nt (55, 4, 3), nt (51, 7, 5), nt (56, 9, 1), nt (44, 13, 3) });
                js::set (ch, "glide", model::glideKnob (.12));
                self->state.changed();
                self->roll.refresh();
                for (auto [comp, name] : { std::pair<juce::Component*, const char*> { &self->roll, "roll-glide" }, { &self->rack, "roll-glide-rack" } })
                {
                    juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String ("beatbench-") + name + ".png"));
                    o.setPosition (0);
                    o.truncate();
                    juce::PNGImageFormat().writeImageToStream (shotOf (*comp), o);
                }
                js::set (cell, "notes", kept);
                ch.getDynamicObject()->removeProperty ("glide");
                self->state.changed();
            }
            juce::String drags;
            {
                // notes dragged with made-up mouse events (no real input): each case starts from the same two notes
                auto cell = js::get (js::get (js::get (model::pat (self->state.project(), patId), "data"), chId), "notes");
                auto holder = js::get (js::get (model::pat (self->state.project(), patId), "data"), chId);
                const auto kept = cell;
                auto& rl = self->roll;
                const auto nt = [] (int p, double s, double l) { return js::obj ({ { "p", p }, { "s", s }, { "l", l }, { "v", .8 } }); };
                const auto all = [&]
                {
                    juce::StringArray t;
                    for (auto& n : *js::get (holder, "notes").getArray())
                        t.add (js::get (n, "p").toString() + "@" + js::get (n, "s").toString() + "+" + js::get (n, "l").toString());
                    return t.joinIntoString ("  ");
                };
                const auto ev = [&rl] (juce::Point<float> at, juce::Point<float> from, int mods = juce::ModifierKeys::leftButtonModifier)
                {
                    const auto now = juce::Time::getCurrentTime();
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods), 0, 0, 0, 0, 0, &rl, &rl, now, from, now, 1, at != from);
                };
                const double sw = rl.stepWidthForTest();
                // where: -1 the start, 0 the middle, 1 the end, 2 just outside the end; then by so many steps and rows
                const auto drag = [&] (const juce::String& what, int note, int where, double steps, int rows, bool both = false)
                {
                    js::set (holder, "notes", juce::Array<juce::var> { nt (48, 4, 4), nt (52, 8.5, 3) });
                    self->state.changed();
                    const auto r = rl.noteRect (note).toFloat();
                    const juce::Point<float> from (where < 0 ? r.getX() + 3 : where == 0 ? r.getCentreX() : where == 1 ? r.getRight() - 3 : r.getRight() + 2, r.getCentreY());
                    const juce::Point<float> to = from.translated (static_cast<float> (steps * sw), static_cast<float> (-rows * r.getHeight()));
                    if (both)
                        rl.handleKey (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0), 'a');
                    rl.mouseMove (ev (from, from, 0));
                    const int edge = rl.hoverEdge, over = rl.hoverNote;
                    rl.mouseDown (ev (from, from));
                    for (int i = 1; i <= 8; ++i)
                        rl.mouseDrag (ev (from + (to - from) * (static_cast<float> (i) / 8), from));
                    rl.mouseUp (ev (to, from));
                    drags << what << ": lit " << (over < 0 ? "nothing" : edge < 0 ? "the start" : edge > 0 ? "the end" : "the note") << ", " << all() << "\n";
                };
                drag ("as they are", 0, 0, 0, 0);
                drag ("moved 3 left", 0, 0, -3, 0);
                drag ("moved 5 left (4 fit)", 0, 0, -5, 0);
                drag ("moved 2 right, 1 up", 0, 0, 2, 1);
                drag ("off the grid, only up", 1, 0, 0, 2);
                drag ("end 2 right", 0, 1, 2, 0);
                drag ("end 2 left", 0, 1, -2, 0);
                drag ("end taken just outside, 1 right", 0, 2, 1, 0);
                drag ("start 2 left", 0, -1, -2, 0);
                drag ("start 2 right", 0, -1, 2, 0);
                drag ("end far past the start", 0, 1, -9, 0);
                drag ("start far past the end", 0, -1, 9, 0);
                drag ("both, end 2 right", 0, 1, 2, 0, true);
                drag ("both, moved 6 left (4 fit)", 1, 0, -6, 0, true);
                js::set (holder, "notes", juce::Array<juce::var> { nt (48, 4, 4), nt (52, 8.5, 3) });
                self->state.changed();
                for (const int where : { -1, 0 })
                {
                    const auto r = rl.noteRect (0).toFloat();
                    const auto at = where < 0 ? r.getTopLeft().translated (3, 6) : r.getCentre();
                    rl.mouseMove (ev (at, at, 0));
                    juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String ("beatbench-roll-grab-") + (where < 0 ? "start" : "note") + ".png"));
                    o.setPosition (0);
                    o.truncate();
                    juce::PNGImageFormat().writeImageToStream (rl.createComponentSnapshot (r.toNearestInt().expanded (120, 60).getIntersection (rl.getLocalBounds()), true, 2.0f), o);
                }
                js::set (holder, "notes", kept);
                self->state.changed();
                rl.refresh();
            }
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
            // the keys' messages (roll.js): duplicate with nothing selected, copy, paste twice (tiles forward),
            // nudge left until the edge, delete
            juce::StringArray said;
            self->roll.onToast = [&said] (const juce::String& t) { said.add (t); };
            auto& rl = self->roll;
            const auto key = [&rl] (juce::juce_wchar c, bool ctrl) { rl.handleKey (juce::KeyPress (c, ctrl ? juce::ModifierKeys::commandModifier : juce::ModifierKeys(), c), c); };
            const auto count = [self, chId, patId] { return js::get (js::get (js::get (model::pat (self->state.project(), patId), "data"), chId), "notes").size(); };
            juce::String keys;
            key ('d', true);
            key ('b', true);
            key ('a', true);
            key ('c', true);
            const int n0 = count();
            key ('v', true);
            const int n1 = count();
            key ('v', true);
            const int n2 = count();
            keys << "notes " << n0 << ", after a paste " << n1 << ", after another " << n2 << "\n";
            for (int i = 0; i < 70; ++i)
                rl.handleKey (juce::KeyPress (juce::KeyPress::leftKey), 0);
            rl.handleKey (juce::KeyPress (juce::KeyPress::deleteKey), 0);
            keys << "after Delete: " << count() << " notes\nsaid: " << said.joinIntoString (" | ") << "\n";
            const auto report2 = report + keys + drags;
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-roll-selftest.txt").replaceWithText (report2);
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
            auto report = "before: " + before + "\nplaced: " + placed + "\nmoved: " + moved + "\ndeleted: " + deleted + "\nCtrl+A " + juce::String (sa ? "yes" : "no") + ", Ctrl+B " + juce::String (dup ? "yes" : "no") + ": clips " + juce::String (count0) + " -> " + juce::String (count1) + "\n";
            auto& S = self->state.project();
            // a loop: drag across the ruler from bar 3 to bar 5
            const juce::Point<float> r0 (ui::Playlist::TLW + 32 * sw + 2, 10), r1 (ui::Playlist::TLW + 64 * sw + 2, 10);
            pl.mouseDown (ev (r0, left, r0));
            pl.mouseDrag (ev (r1, left, r0));
            pl.mouseUp (ev (r1, {}, r0));
            report << "loop: " << (js::truthy (js::get (S, "loop")) ? juce::String (js::toNumber (js::get (S, "loop"), "a")) + ".." + juce::String (js::toNumber (js::get (S, "loop"), "b")) : juce::String ("none")) << "\n";
            // slice the first clip on track 1 in the middle (with the Slice tool, snapped to the beat)
            pl.snap = 4;
            pl.setTool ("slice");
            const int n0 = js::get (S, "clips").size();
            const juce::Point<float> c0 (ui::Playlist::TLW + 8 * sw + 1, ui::Playlist::RU + 25);
            pl.mouseDown (ev (c0, left, c0));
            pl.mouseUp (ev (c0, {}, c0));
            report << "slice: clips " << n0 << " -> " << js::get (S, "clips").size() << "\n";
            pl.setTool ("draw");
            pl.snap = 16;
            // an automation lane for the master, then a point in the middle of it
            js::get (S, "autos").getArray()->add (js::obj ({ { "id", model::nid() }, { "ch", "g" }, { "k", "master" },
                                                              { "pts", juce::Array<juce::var> { js::obj ({ { "s", 0.0 }, { "v", .5 } }), js::obj ({ { "s", 128.0 }, { "v", .5 } }) } } }));
            self->state.changed();
            const auto tracks = js::get (S, "tracks").getArray()->size();
            const juce::Point<float> l0 (ui::Playlist::TLW + 64 * sw, static_cast<float> (ui::Playlist::RU + tracks * 50 + 10));
            pl.mouseDown (ev (l0, left, l0));
            pl.mouseUp (ev (l0, {}, l0));
            const auto pts = js::get (js::get (S, "autos")[js::get (S, "autos").size() - 1], "pts");
            report << "lane points: " << pts.size() << ", the new one at step " << js::toNumber (pts[1], "s") << " value " << js::toNumber (pts[1], "v") << "\n";
            // track 2 off with its light
            const juce::Point<float> led (15, ui::Playlist::RU + 50 + 25);
            pl.mouseDown (ev (led, left, led));
            report << "track 2 off: " << (js::truthy (js::get (js::get (S, "tracks")[1], "mute")) ? "yes" : "no") << "\n";
            if (! self->workspace.layout().win ("list").open)
                self->workspace.toggle ("list");
            self->playlistWindow.refresh();
            {
                // the keys' messages (list.js): duplicate with nothing picked, copy, paste twice (tiles on), the edge
                juce::StringArray said;
                const auto keep = pl.onToast;
                pl.onToast = [&said] (const juce::String& t) { said.add (t); };
                const auto key = [&pl] (juce::juce_wchar c, bool ctrl) { pl.handleKey (juce::KeyPress (c, ctrl ? juce::ModifierKeys::commandModifier : juce::ModifierKeys(), c), c); };
                const auto nClips = [&S] { return js::get (S, "clips").size(); };
                key ('d', true);
                key ('b', true);
                key ('a', true);
                key ('c', true);
                const int k0 = nClips();
                key ('v', true);
                const int k1 = nClips();
                key ('v', true);
                const int k2 = nClips();
                for (int i = 0; i < 400; ++i)
                    pl.handleKey (juce::KeyPress (juce::KeyPress::leftKey), 0);
                pl.handleKey (juce::KeyPress (juce::KeyPress::escapeKey), 0);
                report << "clips " << k0 << ", pasted " << k1 << ", pasted again " << k2 << "; said: ";
                juce::StringArray uniq;
                for (auto& t : said)
                    uniq.addIfNotAlreadyThere (t);
                report << uniq.joinIntoString (" | ") << "\n";
                pl.onToast = keep;
            }
            {
                // the clip under the mouse lifts a little (a picture: beatbench-list-hover.png)
                const juce::Point<float> over (static_cast<float> (ui::Playlist::TLW + 20), static_cast<float> (ui::Playlist::RU + 30));
                pl.mouseMove (ev (over, {}, over));
                juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-list-hover.png"));
                o.setPosition (0);
                o.truncate();
                juce::PNGImageFormat().writeImageToStream (pl.createComponentSnapshot ({ 0, 0, 500, 160 }), o);
            }
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-list-selftest.txt").replaceWithText (report);
            juce::Timer::callAfterDelay (300, [self]
            {
                if (self == nullptr)
                    return;
                juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-list-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (self->playlistWindow.createComponentSnapshot (self->playlistWindow.getLocalBounds()), out);
                out.flush();
                juce::JUCEApplicationBase::quit();
            });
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
            self->giveOwnMix (js::get (js::get (self->state.project(), "channels")[0], "id").toString(), true);
            const juce::Point<float> p (8 + (ui::MixerView::stripW + 6) * 1 + ui::MixerView::stripW / 2.0f, 20);
            mv.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
                                            &mv, &mv, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false));
            // playing, so the meters and the spectrum move
            if (! self->live.isPlaying())
                self->togglePlay();
            juce::Timer::callAfterDelay (1800, [self]
            {
                if (self == nullptr)
                    return;
                const auto img = shotOf (self->mixerView);
                juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-mix-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (img, out);
                out.flush();
                // and the channel rack on its own (it may be under the mixer)
                juce::FileOutputStream rackOut (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rack-selftest.png"));
                rackOut.setPosition (0);
                rackOut.truncate();
                juce::PNGImageFormat().writeImageToStream (shotOf (self->rack), rackOut);
                rackOut.flush();
                // the master selected: its clipper scope and the automatic sidechain box
                auto& mv2 = self->mixerView;
                const juce::Point<float> m (8 + ui::MixerView::stripW / 2.0f, 20);
                mv2.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), m, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
                                                 &mv2, &mv2, juce::Time::getCurrentTime(), m, juce::Time::getCurrentTime(), 1, false));
                juce::Timer::callAfterDelay (800, [self]
                {
                    if (self == nullptr)
                        return;
                    juce::FileOutputStream o2 (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-mix-master.png"));
                    o2.setPosition (0);
                    o2.truncate();
                    juce::PNGImageFormat().writeImageToStream (self->mixerView.createComponentSnapshot (self->mixerView.getLocalBounds()), o2);
                    o2.flush();
                    if (self->live.isPlaying())
                        self->togglePlay();
                    juce::JUCEApplicationBase::quit();
                });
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
    // Beatbench.exe --sampler-selftest: import a tone file onto the channel rack (as a drop there
    // does), then check My sounds, the new sampler channel and a render of the pattern; save a picture
    // of the browser; write %TEMP%\beatbench-sampler-selftest.txt and quit.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--sampler-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self, selfTestData]
        {
            if (self == nullptr)
                return;
            const auto wav = selfTestData.getChildFile ("Test_tone  A440.wav");
            juce::AudioBuffer<float> b (2, 24000);
            for (int i = 0; i < 24000; ++i)
            {
                b.setSample (0, i, .5f * std::sin (6.283185307f * 440 * i / 48000.0f) * (1 - i / 24000.0f));
                b.setSample (1, i, .3f * std::sin (6.283185307f * 440 * i / 48000.0f) * (1 - i / 24000.0f));
            }
            io::writeWav (wav, b, 48000, 24);
            self->importFiles ({ wav }, {}, true);
            juce::Timer::callAfterDelay (2500, [self]
            {
                if (self == nullptr)
                    return;
                juce::String report;
                report << "library: " << self->library.count ({}) << " sound(s)";
                if (! self->library.allItems().empty())
                    report << ", first \"" << self->library.allItems().front().name << "\" " << juce::String (self->library.allItems().front().dur, 2) << " s, "
                           << self->library.allItems().front().chs << " channel(s)";
                report << "\n";
                const auto sel = model::chan (self->state.project(), js::get (self->state.project(), "sel"));
                report << "selected channel: " << js::get (sel, "name").toString() << " (" << js::get (sel, "type").toString() << "), sample "
                       << js::get (js::get (sel, "smp"), "sid").toString() << "\n";
                // a step on the new channel, then the pattern rendered
                auto S = js::deepCopy (self->state.project());
                auto cell = model::cell (model::curPat (S), js::get (sel, "id").toString());
                if (auto* st = js::get (cell, "steps").getArray())
                    st->set (0, 1);
                for (auto& c : *js::get (S, "channels").getArray())
                    js::set (c, "mute", ! js::looseEquals (js::get (c, "id"), js::get (sel, "id")));
                engine::SongRenderOptions o;
                o.what = "pattern";
                o.sampleRate = 48000;
                o.tail = false;
                const auto r = engine::renderSong (S, o);
                float peakL = 0, peakR = 0;
                for (size_t i = 0; i < r.left.size(); ++i)
                {
                    peakL = std::max (peakL, std::abs (r.left[i]));
                    peakR = std::max (peakR, std::abs (r.right[i]));
                }
                report << "pattern with only the sampler: peak L " << juce::String (peakL, 3) << ", R " << juce::String (peakR, 3) << ", voices " << r.voicesPlayed << "\n";
                juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-sampler-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                out.flush();
                // the sampler window: chop the sound into 4, then click the wave a third of the way in
                self->rack.onOpenSampler (js::get (sel, "id").toString());
                self->state.commit();
                auto smp = js::get (model::chan (self->state.project(), js::get (sel, "id")), "smp");
                js::set (js::get (smp, "sl"), "on", true);
                js::set (js::get (smp, "sl"), "n", 4);
                sampler::autoSlice (smp, 120);
                self->state.changed();
                self->samplerView.listenAt (.3);
                report << "sampler window: channel " << self->samplerView.channelId() << ", slices " << js::get (js::get (smp, "sl"), "pts").size() + 1 << "\n";
                // a .bbz carries the sample: saved, the sample taken out of the store, opened again
                {
                    const auto sidNow = js::get (smp, "sid").toString();
                    const auto bbz = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-selftest-data").getChildFile ("carry.bbz");
                    self->projectFile = bbz;
                    self->saveProject (false);
                    sampler::SampleStore::shared().remove (sidNow);
                    const bool gone = sampler::SampleStore::shared().find (sidNow) == nullptr;
                    self->openProject (bbz);
                    report << ".bbz: " << juce::String (bbz.getSize() / 1024) << " KB, sample gone before opening " << (gone ? "yes" : "no") << ", back after "
                           << (sampler::SampleStore::shared().find (sidNow) != nullptr ? "yes" : "no") << "\n";
                }
                juce::Timer::callAfterDelay (150, [self, report]
                {
                    if (self == nullptr)
                        return;
                    auto rep = report;
                    rep << "after a click on the wave: note playing " << (self->engine.isClipPlaying() ? "yes" : "no") << ", " << juce::String (self->engine.clipPlayed() / self->engine.getSampleRate(), 3) << " s in\n";
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-sampler-selftest.txt").replaceWithText (rep);
                    juce::FileOutputStream w (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-sampler-window.png"));
                    w.setPosition (0);
                    w.truncate();
                    juce::PNGImageFormat().writeImageToStream (self->samplerView.createComponentSnapshot (self->samplerView.getLocalBounds()), w);
                    w.flush();
                    juce::JUCEApplicationBase::quit();
                });
            });
        });
    }
    // Beatbench.exe --smpedit-selftest: a drum loop in the sampler; every tab at three window sizes on one
    // picture each (beatbench-smpedit-<n>.png), then an edit saved to a new channel, Reset and a held key,
    // reported in %TEMP%\\beatbench-smpedit-selftest.txt.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--smpedit-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            juce::String report;
            const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            engine::SongRenderOptions o;
            o.what = "pattern";
            o.sampleRate = 48000;
            o.tail = false;
            const auto r = engine::renderSong (self->state.project(), o);
            const auto sid = sampler::SampleStore::shared().store ({ r.left, r.right }, 48000, "Dusty drum loop 92");
            self->library.addItem (sid, "Dusty drum loop 92", {}, static_cast<double> (r.left.size()) / 48000, 2);
            self->addSampler (sid, "Dusty drum loop 92");
            auto& v = self->samplerView;
            const auto chId = js::get (self->state.project(), "sel").toString();
            self->rack.onOpenSampler (chId);
            const auto smpOf = [self] (const juce::String& id) { return js::get (model::chan (self->state.project(), id), "smp"); };
            const auto was = v.getBounds();
            report << "window content " << was.getWidth() << "x" << was.getHeight() << "\n";
            // something set on every tab, so each shows all it has
            {
                auto m = smpOf (chId);
                js::set (js::get (m, "env"), "on", true);
                js::set (js::get (m, "flt"), "type", "lp");
                js::set (m, "loop", true);
                js::set (m, "fi", .05);
                js::set (m, "fo", .2);
                js::set (js::get (m, "fit"), "beats", 8);
                js::set (js::get (m, "sl"), "on", true);
                sampler::autoSlice (m, 120);
                sampler::setSlicePitch (m, 1, 5);
                sampler::setSlicePitch (m, 2, -7);
                self->state.changed();
                v.refresh();
                v.showTab (5);
                report << "dragging slice 4's number up 30 px: " << v.dragSlicePitchForTest (3, 30) << " semitones\n";
            }
            int n = 0;
            for (const auto size : { juce::Point<int> (1000, 670), juce::Point<int> (760, 565), juce::Point<int> (600, 520) })
            {
                v.setBounds (0, 0, size.x, size.y);
                juce::Image sheet (juce::Image::RGB, size.x * 2 + 10, size.y * 3 + 20, true);
                for (int t = 0; t < 6; ++t)
                {
                    juce::Graphics g (sheet); // (gone before the picture is written: it draws when it ends)
                    v.showTab (t);
                    const auto room = v.cardsForTest();
                    report << size.x << "x" << size.y << " tab " << t << ": " << room.x << " high in " << room.y << (room.x > room.y ? "  SCROLLS" : "") << "\n";
                    g.drawImageAt (v.createComponentSnapshot (v.getLocalBounds()), (t % 2) * (size.x + 10), (t / 2) * (size.y + 10));
                }
                juce::FileOutputStream w (tmp.getChildFile ("beatbench-smpedit-" + juce::String (n++) + ".png"));
                w.setPosition (0);
                w.truncate();
                juce::PNGImageFormat().writeImageToStream (sheet, w);
            }
            v.setBounds (was);
            v.showTab (0);
            // Reset, an edit, Save to new channel
            v.resetChanges();
            report << "after Reset: edited " << (v.isEdited() ? "yes" : "no") << ", envelope " << (js::truthy (js::get (js::get (smpOf (chId), "env"), "on")) ? "on" : "off") << "\n";
            self->edit ([&] (juce::var&) { auto m = smpOf (chId); js::set (m, "s", .25); js::set (m, "e", .5); js::set (m, "rev", true); });
            report << "after a trim: edited " << (v.isEdited() ? "yes" : "no") << "\n";
            const int chans = js::get (self->state.project(), "channels").size();
            const auto made = v.saveToNewChannel();
            const auto nch = model::chan (self->state.project(), made);
            const auto a = sampler::SampleStore::shared().find (sid), b = sampler::SampleStore::shared().find (js::get (smpOf (made), "sid").toString());
            report << "saved: channels " << chans << " -> " << js::get (self->state.project(), "channels").size() << ", \"" << js::get (nch, "name").toString() << "\", "
                   << (a != nullptr ? juce::String (a->seconds(), 3) : "?") << " s -> " << (b != nullptr ? juce::String (b->seconds(), 3) : "?") << " s, reversed now "
                   << (js::truthy (js::get (smpOf (made), "rev")) ? "yes" : "no") << "\n"
                   << "the first channel: same sample " << (js::get (smpOf (chId), "sid").toString() == sid ? "yes" : "no") << ", start " << js::get (smpOf (chId), "s").toString() << ", end "
                   << js::get (smpOf (chId), "e").toString() << "; window shows the new one " << (v.channelId() == made ? "yes" : "no") << "; My sounds " << self->library.count ({}) << "\n";
            self->undo (false);
            report << "after Undo: channels " << js::get (self->state.project(), "channels").size() << ", first channel's start " << js::get (smpOf (chId), "s").toString() << "\n";
            report << "key held: " << (v.onKey (chId, 60, true) ? "live" : "not live") << "\n";
            self->selfTestPeak = 0;
            juce::Timer::callAfterDelay (400, [self, report, tmp, chId]
            {
                if (self == nullptr)
                    return;
                auto rep = report;
                rep << "peak while held " << juce::String (self->selfTestPeak, 3) << "\n";
                self->samplerView.onKey (chId, 60, false);
                tmp.getChildFile ("beatbench-smpedit-selftest.txt").replaceWithText (rep);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --smppitch-selftest: a 440 Hz tone in the sampler; its Pitch slider, the keys, Keep, the
    // root note and Save, with and without a fit to the tempo: the pitch of all that is played is measured.
    // Reported in %TEMP%\\beatbench-smppitch-selftest.txt.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--smppitch-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        struct Run
        {
            juce::String rep, id;
            int step = 0;
        };
        auto run = std::make_shared<Run>();
        const auto pitchOf = [] (const std::vector<float>& x, double sr)
        {
            // upward zero crossings between .1 and .4 s, or as much as there is
            const auto a = static_cast<size_t> (.1 * sr), b = std::min (x.size(), static_cast<size_t> (.4 * sr));
            int n = 0;
            double first = 0, last = 0;
            for (size_t i = a + 1; i < b; ++i)
                if (x[i - 1] < 0 && x[i] >= 0)
                {
                    const double t = static_cast<double> (i) - static_cast<double> (x[i]) / static_cast<double> (x[i] - x[i - 1]);
                    if (n++ == 0)
                        first = t;
                    last = t;
                }
            return n > 1 ? (n - 1) * sr / (last - first) : 0.0;
        };
        const auto heard = samplerView.onPlay;
        samplerView.onPlay = [self, run, heard, pitchOf] (const juce::var& ch, std::optional<double> p, double dur, const sampler::NoteOptions& o, double skip)
        {
            const double sr = self->engine.getSampleRate();
            const auto y = sampler::renderNote (ch, p, dur, .85, sr, static_cast<double> (js::get (self->state.project(), "bpm")), o, sampler::SampleStore::shared(), nullptr);
            run->rep << "    played: " << juce::String (pitchOf (y.first, sr), 1) << " Hz, " << juce::String (static_cast<double> (y.first.size()) / sr, 2) << " s" << (skip > 0 ? " (goes on)" : "") << "\n";
            return heard (ch, p, dur, o, skip);
        };
        const auto channelPitch = [self, pitchOf] (const juce::String& id)
        {
            // the channel's first step in the rack, as the song engine plays it
            auto S = js::deepCopy (self->state.project());
            auto c = model::cell (model::curPat (S), id);
            js::set (c, "notes", juce::Array<juce::var>());
            js::get (c, "steps").getArray()->set (0, 1);
            for (auto& x : *js::get (S, "channels").getArray())
                js::set (x, "mute", js::get (x, "id").toString() != id);
            engine::SongRenderOptions o;
            o.what = "pattern";
            o.sampleRate = 48000;
            o.tail = false;
            return juce::String (pitchOf (engine::renderSong (S, o).left, 48000), 1) + " Hz";
        };
        std::vector<std::function<void()>> steps;
        const auto say = [run] (const juce::String& t) { run->rep << t << "\n"; };
        const auto slide = [self, say] (double v) { say ("Pitch slider to " + juce::String (v) + (self->samplerView.slideForTest ("tune", v) ? "" : ": NO SLIDER")); };
        steps.push_back ([self, run]
        {
            std::vector<float> x (96000);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = .5f * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * 440 * static_cast<double> (i) / 48000));
            const auto sid = sampler::SampleStore::shared().store ({ x }, 48000, "Tone 440");
            self->library.addItem (sid, "Tone 440", {}, 2, 1);
            self->addSampler (sid, "Tone 440", 60, true);
            run->id = js::get (self->state.project(), "sel").toString();
            self->rack.onOpenSampler (run->id);
            self->samplerView.showTab (1);
        });
        for (const juce::String mode : { "as it is", "fitted, keeping the pitch", "fitted, like a record" })
        {
            steps.push_back ([self, run, say, mode]
            {
                say ("== " + mode);
                auto fit = js::get (js::get (model::chan (self->state.project(), run->id), "smp"), "fit");
                js::set (fit, "beats", mode == "as it is" ? 0 : 5); // (2.5 s at 120)
                js::set (fit, "mode", mode.contains ("record") ? "resample" : "stretch");
                self->state.changed();
            });
            steps.push_back ([slide] { slide (7); });
            steps.push_back ([slide] { slide (-12); });
            steps.push_back ([say, run, channelPitch] { say ("a step in the rack: " + channelPitch (run->id)); });
            steps.push_back ([slide] { slide (0); });
        }
        steps.push_back ([self, run]
        {
            js::set (js::get (js::get (model::chan (self->state.project(), run->id), "smp"), "fit"), "beats", 0);
            self->state.changed();
        });
        steps.push_back ([self, say] { say ("== keys"); say ("C6 clicked, the button says: " + self->samplerView.pressKeyForTest (84, true)); });
        steps.push_back ([self, say, run, channelPitch]
        {
            say ("kept: pitch " + js::get (model::chan (self->state.project(), run->id), "tune").toString() + ", a step in the rack: " + channelPitch (run->id));
            self->samplerView.play();
        });
        steps.push_back ([self, say, run, channelPitch]
        {
            const auto made = self->samplerView.saveToNewChannel();
            say ("saved to a new channel: its step " + channelPitch (made) + ", its pitch setting " + js::get (model::chan (self->state.project(), made), "tune").toString() + ", the first one's step "
                 + channelPitch (run->id));
            self->undo (false);
            self->samplerView.showChannel (run->id);
            say ("E5 clicked, the button says: " + self->samplerView.pressKeyForTest (76, false));
        });
        steps.push_back ([slide] { slide (0); });
        steps.push_back ([self, say] { say ("== root note C4 to C5"); self->samplerView.setRoot (72); });
        steps.push_back ([self, run]
        {
            const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            self->samplerView.pressKeyForTest (84, false);
            juce::FileOutputStream w (tmp.getChildFile ("beatbench-smppitch.png"));
            w.setPosition (0);
            w.truncate();
            juce::PNGImageFormat().writeImageToStream (shotOf (self->samplerView), w);
            tmp.getChildFile ("beatbench-smppitch-selftest.txt").replaceWithText (run->rep);
            juce::JUCEApplicationBase::quit();
        });
        for (size_t i = 0; i < steps.size(); ++i)
            juce::Timer::callAfterDelay (1500 + static_cast<int> (i) * 600, [self, f = steps[i]] { if (self != nullptr) f(); });
    }
    // Beatbench.exe --seek-selftest: the song plays, the playlist's playhead is dragged (silent meanwhile)
    // and let go, then the start marker; then a long sound from My sounds is previewed and stopped three
    // ways. Reported in %TEMP%\\beatbench-seek-selftest.txt, pictured in beatbench-seek-*.png.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--seek-selftest"))
    {
        struct Run
        {
            juce::String rep;
            double before = 0;
        };
        auto run = std::make_shared<Run>();
        juce::Component::SafePointer<MainComponent> self (this);
        const auto at = [self] (int ms, std::function<void()> f)
        {
            juce::Timer::callAfterDelay (ms, [self, f] { if (self != nullptr) f(); });
        };
        const auto ev = [] (juce::Component& c, float x, float y, int mods = juce::ModifierKeys::leftButtonModifier)
        {
            const juce::Point<float> p (x, y);
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (mods), 0, 0, 0, 0, 0, &c, &c, juce::Time::getCurrentTime(), p,
                                     juce::Time::getCurrentTime(), 1, false);
        };
        const auto shot = [] (juce::Component& c, const juce::String& name)
        {
            const auto img = shotOf (c);
            juce::FileOutputStream w (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-seek-" + name + ".png"));
            w.setPosition (0);
            w.truncate();
            juce::PNGImageFormat().writeImageToStream (img, w);
        };
        const auto xOf = [this] (double step) { return static_cast<float> (ui::Playlist::TLW + (step - playlist.viewStart()) * (playlist.getWidth() - ui::Playlist::TLW) / playlist.viewSteps()); };
        at (1500, [this]
        {
            workspace.show ("list");
            js::set (state.project(), "mode", "song");
            state.changed();
            togglePlay();
        });
        at (3000, [this, run, ev, xOf, shot]
        {
            auto& pl = playlist;
            run->before = live.currentStep();
            const float x = xOf (pl.playheadStep());
            pl.mouseDown (ev (pl, x, 10));
            pl.mouseDrag (ev (pl, xOf (30), 10));
            pl.mouseDrag (ev (pl, xOf (33), 10));
            shot (pl, "drag");
            run->rep << "song playing at step " << juce::String (run->before, 1) << ", playhead taken in the ruler and dragged to about step 33 (snap: a bar)\n";
        });
        at (3500, [this, run] { selfTestPeak = 0; run->before = live.currentStep(); });
        at (3900, [this, run, ev, xOf]
        {
            run->rep << "held for 0.9 s: peak " << juce::String (selfTestPeak, 4) << ", moved " << juce::String (live.currentStep() - run->before, 2) << " steps\n";
            playlist.mouseUp (ev (playlist, xOf (33), 10));
        });
        at (4400, [this, run, ev, xOf]
        {
            run->rep << "0.5 s after letting go: step " << juce::String (live.currentStep(), 1) << " (32 + about " << juce::String (.5 / model::stepSec (state.project()), 1) << "), peak "
                     << juce::String (selfTestPeak, 3) << "\n";
            // from the clips' area, with Alt: no snap
            auto& pl = playlist;
            const int alt = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier;
            pl.mouseDown (ev (pl, xOf (pl.playheadStep()), 60));
            pl.mouseDrag (ev (pl, xOf (10), 60, alt));
            pl.mouseUp (ev (pl, xOf (10), 60, alt));
        });
        at (4700, [this, run, ev, xOf, shot]
        {
            run->rep << "dragged on the clips to 10 with Alt, 0.3 s later: step " << juce::String (live.currentStep(), 1) << ", clips " << js::get (state.project(), "clips").size() << "\n";
            togglePlay();
            auto& pl = playlist;
            const float x = xOf (js::toNumber (state.project(), "start") * 16);
            pl.mouseDown (ev (pl, x + 4, 14));
            pl.mouseDrag (ev (pl, xOf (48), 14));
            pl.mouseUp (ev (pl, xOf (48), 14));
            run->rep << "start marker dragged to bar 4: start " << js::get (state.project(), "start").toString() << "\n";
            shot (pl, "start");
            togglePlay();
        });
        at (5100, [this, run]
        {
            run->rep << "played from there, 0.4 s later: step " << juce::String (live.currentStep(), 1) << "\n";
            togglePlay();
            undo (false);
            run->rep << "undo: start " << js::get (state.project(), "start").toString() << "\n";
            // a five-second sound in My sounds
            std::vector<float> tone (48000 * 5);
            for (size_t i = 0; i < tone.size(); ++i)
                tone[i] = .2f * static_cast<float> (std::sin (.03 * static_cast<double> (i)));
            const auto sid = sampler::SampleStore::shared().store ({ tone }, 48000, "Long drone");
            library.addItem (sid, "Long drone", {}, 5, 1);
            library.setOpen ({}, true);
            browser.refresh();
        });
        const auto press = [this, ev] { const auto r = browser.rowForTest (library.allItems().front().id); browser.mouseDown (ev (browser, 100, static_cast<float> (r.getCentreY()))); };
        const auto state1 = [this, run] (const juce::String& what)
        {
            run->rep << what << ": playing " << (engine.isClipPlaying() ? "yes" : "no") << ", stop shown " << (browser.showsStop() ? "yes" : "no") << "\n";
        };
        at (5400, press);
        at (6200, [this, state1, shot, press] { state1 ("sound clicked, 0.8 s later"); shot (browser, "browser"); press(); });
        at (6500, [state1, press] { state1 ("clicked again"); press(); });
        at (7300, [this, state1, ev] { state1 ("clicked once more"); const auto b = browser.stopBar(); browser.mouseDown (ev (browser, static_cast<float> (b.getRight() - 20), static_cast<float> (b.getCentreY()))); });
        at (7600, [state1, press] { state1 ("Stop bar"); press(); });
        at (8300, [this] { keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)); });
        at (8600, [this, run, state1, press] { state1 ("Escape"); press(); });
        at (9300, [this] { toolbar.onStop(); });
        at (9600, [run, state1]
        {
            state1 ("the toolbar's Stop");
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-seek-selftest.txt").replaceWithText (run->rep);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --midi-selftest: a MIDI file (written here with JUCE: a bass line and a drum beat)
    // into the import window, a picture of it, Import, and a report of what the project got.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--midi-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self, selfTestData]
        {
            if (self == nullptr)
                return;
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (96);
            juce::MidiMessageSequence meta, bass, drums;
            meta.addEvent (juce::MidiMessage::tempoMetaEvent (500000));
            bass.addEvent (juce::MidiMessage::textMetaEvent (3, "Bass"));
            bass.addEvent (juce::MidiMessage::programChange (1, 38));
            for (int i = 0; i < 8; ++i)
            {
                bass.addEvent (juce::MidiMessage::noteOn (1, 36 + (i % 4) * 3, (juce::uint8) 100), i * 96.0);
                bass.addEvent (juce::MidiMessage::noteOff (1, 36 + (i % 4) * 3), i * 96.0 + 80);
            }
            for (int i = 0; i < 16; ++i)
            {
                const int key = i % 4 == 0 ? 36 : i % 4 == 2 ? 38 : 42;
                drums.addEvent (juce::MidiMessage::noteOn (10, key, (juce::uint8) 110), i * 48.0);
                drums.addEvent (juce::MidiMessage::noteOff (10, key), i * 48.0 + 20);
            }
            for (auto* q : { &bass, &drums })
                q->updateMatchedPairs();
            mf.addTrack (meta);
            mf.addTrack (bass);
            mf.addTrack (drums);
            const auto f = selfTestData.getChildFile ("Test beat.mid");
            selfTestData.createDirectory();
            {
                juce::FileOutputStream out (f);
                mf.writeTo (out, 1);
            }
            const int chans0 = js::get (self->state.project(), "channels").size(), pats0 = js::get (self->state.project(), "patterns").size();
            self->openMidi (f);
            juce::Timer::callAfterDelay (400, [self] { if (self != nullptr) self->midiDialog.listen (0); }); // Listen to the first part
            juce::Timer::callAfterDelay (1400, [self, chans0, pats0]
            {
                if (self == nullptr)
                    return;
                juce::String report;
                report << "dialog open: " << (self->midiDialog.isVisible() ? "yes" : "no") << "\nwhat: " << self->midiDialog.whatItWillDo() << "\n";
                report << "listening to part " << self->midiDialog.listeningTo() << ", clip playing: " << (self->engine.isClipPlaying() ? "yes" : "no") << "\n";
                {
                    juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-midi-selftest.png"));
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                }
                self->midiDialog.importNow();
                report << "after Import: listening " << self->midiDialog.listeningTo() << "\n";
                const auto& S = self->state.project();
                report << "after Import: channels " << chans0 << " -> " << js::get (S, "channels").size() << ", patterns " << pats0 << " -> " << js::get (S, "patterns").size()
                       << ", bpm " << js::get (S, "bpm").toString() << ", current " << js::get (model::curPat (S), "name").toString() << "\n";
                self->undo (false);
                report << "after Ctrl+Z: channels " << js::get (self->state.project(), "channels").size() << "\n";
                juce::Timer::callAfterDelay (200, [self, report]
                {
                    if (self == nullptr)
                        return;
                    const auto r2 = report + "0.2 s after Import: clip playing " + (self->engine.isClipPlaying() ? "yes" : "no") + "\n";
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-midi-selftest.txt").replaceWithText (r2);
                    juce::JUCEApplicationBase::quit();
                });
            });
        });
    }
    // live MIDI test: two made-up keyboards, routed to Bass and Pad; a note heard with the song stopped,
    // then a recording in Pattern mode; the report goes to %TEMP%\beatbench-livemidi-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--livemidi-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            auto& S0 = self->state.project();
            juce::String bassId, padId;
            for (auto& c : *js::get (S0, "channels").getArray())
            {
                if (js::get (c, "name").toString() == "Bass")
                    bassId = js::get (c, "id").toString();
                if (js::get (c, "name").toString() == "Pad")
                    padId = js::get (c, "id").toString();
            }
            std::vector<midi::Route> r (2);
            r[0].device = "kbdA";
            r[0].deviceName = "Keyboard A";
            r[0].target = bassId;
            r[1].device = "kbdB";
            r[1].deviceName = "Keyboard B";
            r[1].target = padId;
            self->edit ([&] (juce::var& S)
            {
                midi::setRoutes (S, r);
                js::set (S, "mode", "pattern");
                for (auto& c : *js::get (S, "channels").getArray()) // only the live notes heard
                    js::set (c, "mute", js::get (c, "id").toString() != bassId && js::get (c, "id").toString() != padId);
            });
            self->selfTestPeak = 0;
            const auto now = juce::Time::getMillisecondCounterHiRes();
            self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::noteOn (1, 40, (juce::uint8) 110), now);
            // the wheels: a bend up while the note is held, back to the centre; the mod wheel halfway (Bass's Tone)
            self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::pitchWheel (1, 16383), now + 100);
            self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::pitchWheel (1, 8192), now + 250);
            self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::controllerEvent (1, 1, 64), now + 260);
            juce::Timer::callAfterDelay (400, [self]
            {
                if (self == nullptr)
                    return;
                self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::noteOff (1, 40), juce::Time::getMillisecondCounterHiRes());
                const float heard = self->selfTestPeak;
                // now record (after the count-in, when it is on): both keyboards play while the pattern loops
                const int ci = static_cast<int> (self->countInMs());
                self->toggleRecord();
                auto rep = std::make_shared<juce::String> ("a live note with the song stopped: peak " + juce::String (heard, 3) + "\n");
                *rep << "count-in " << ci << " ms, counting in: " << (self->countingIn ? "yes" : "no") << ", playing during it: " << (self->live.isPlaying() ? "yes" : "no") << "\n";
                for (int i = 0; i < 4; ++i)
                    juce::Timer::callAfterDelay (ci + 300 + i * 350, [self, i]
                    {
                        if (self == nullptr)
                            return;
                        const auto t = juce::Time::getMillisecondCounterHiRes();
                        self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::noteOn (1, 36 + i * 2, (juce::uint8) 100), t);
                        self->liveMidi.handle ("kbdB", "Keyboard B", juce::MidiMessage::noteOn (3, 60 + i, (juce::uint8) 80), t);
                        juce::Timer::callAfterDelay (200, [self, i]
                        {
                            if (self == nullptr)
                                return;
                            const auto t2 = juce::Time::getMillisecondCounterHiRes();
                            self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::noteOff (1, 36 + i * 2), t2);
                            self->liveMidi.handle ("kbdB", "Keyboard B", juce::MidiMessage::noteOff (3, 60 + i), t2);
                        });
                    });
                juce::Timer::callAfterDelay (ci + 1900, [self, rep]
                {
                    if (self == nullptr)
                        return;
                    self->toggleRecord(); // stop recording: the take goes into the pattern
                    const auto& S = self->state.project();
                    for (auto& c : *js::get (S, "channels").getArray())
                    {
                        const auto notes = js::get (model::cell (model::curPat (S), js::get (c, "id").toString()), "notes");
                        if (js::get (c, "name").toString() == "Bass" || js::get (c, "name").toString() == "Pad")
                        {
                            *rep << js::get (c, "name").toString() << ": " << notes.size() << " notes in " << js::get (model::curPat (S), "name").toString() << " (";
                            for (int k = 0; k < notes.size(); ++k)
                                *rep << (k > 0 ? ", " : "") << notes[k]["p"].toString() << "@" << juce::String (static_cast<double> (notes[k]["s"]), 2);
                            *rep << ")\n";
                        }
                    }
                    for (auto& c : *js::get (S, "channels").getArray())
                        if (js::get (c, "name").toString() == "Bass" || js::get (c, "name").toString() == "Pad")
                            *rep << js::get (c, "name").toString() << " tone " << js::get (c, "tone").toString() << (js::get (c, "name").toString() == "Bass" ? " (the mod wheel at 64: 0.5)\n" : " (untouched)\n");
                    *rep << "render-ahead " << juce::String (self->live.aheadTime() * 1000, 1) << " ms, device block " << (self->deviceManager.getCurrentAudioDevice() != nullptr ? self->deviceManager.getCurrentAudioDevice()->getCurrentBufferSizeSamples() : 0)
                         << ", short blocks " << self->live.underruns() << "\n";
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-livemidi-selftest.txt").replaceWithText (*rep);
                    // a picture of the MIDI window (the devices listed, not opened)
                    self->midiPanel.open (self->liveMidi.devices(), self->state.project(), 1);
                    {
                        juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-midipanel.png"));
                        out.setPosition (0);
                        out.truncate();
                        juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                    }
                    juce::JUCEApplicationBase::quit();
                });
            });
        });
    }
    // Beatbench.exe --vst3-selftest <folder>: the test synth from the folder (scanned into the self-test's
    // own catalogue) added as a channel, notes put in the current pattern and played; its window opened
    // and pictured; its state saved into the project. Report: %TEMP%\beatbench-vst3-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--vst3-selftest"))
    {
        const auto cmd = juce::JUCEApplicationBase::getCommandLineParameterArray();
        const auto folder = cmd[cmd.indexOf ("--vst3-selftest") + 1];
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self, folder]
        {
            if (self == nullptr)
                return;
            const auto helper = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("bb-plugin-scan.exe");
            self->pluginCatalog->rescan (helper, juce::StringArray (folder), true);
            auto rep = std::make_shared<juce::String>();
            // a control without plug-ins: the demo's current pattern, played (master meter) and exported
            if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--control"))
            {
                self->edit ([] (juce::var& S) { js::set (S, "mode", "pattern"); });
                if (self->workspace.layout().win ("mix").open)
                    self->workspace.toggle ("mix");
                self->live.takeMeter ("master");
                self->togglePlay();
                juce::Timer::callAfterDelay (4500, [self]
                {
                    if (self == nullptr)
                        return;
                    const auto m = self->live.takeMeter ("master");
                    self->togglePlay();
                    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-control.wav");
                    double secs = 0;
                    renderToFile (js::deepCopy (self->state.project()), "pattern", "wav", 48000, false, 192, wav, &secs);
                    juce::AudioFormatManager fm;
                    fm.registerBasicFormats();
                    float peak = 0;
                    if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav)); rd != nullptr)
                    {
                        juce::AudioBuffer<float> b (2, static_cast<int> (rd->lengthInSamples));
                        rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                        peak = b.getMagnitude (0, b.getNumSamples());
                    }
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-selftest.txt")
                        .replaceWithText ("control (no plug-ins): playing peak " + juce::String (std::max (m.first, m.second), 3) + ", export peak " + juce::String (peak, 3) + "\n");
                    juce::JUCEApplicationBase::quit();
                });
                return;
            }
            juce::String synthId;
            for (auto& d : self->pluginCatalog->instruments())
                if (d.name == "BB Test Synth")
                    synthId = d.createIdentifierString();
            *rep << "catalogue: " << self->pluginCatalog->list().getNumTypes() << " plug-ins; the synth " << (synthId.isNotEmpty() ? "found" : "MISSING") << "\n";
            // only the plug-in is heard
            self->edit ([] (juce::var& S)
            {
                for (auto& c : *js::get (S, "channels").getArray())
                    js::set (c, "mute", true);
                js::set (S, "mode", "pattern");
            });
            self->addPluginChannel (synthId);
            const auto chId = js::get (self->state.project(), "sel").toString();
            *rep << "channel: " << js::get (model::chan (self->state.project(), chId), "type").toString() << " " << js::get (model::chan (self->state.project(), chId), "name").toString()
                 << ", instance " << (self->pluginVoices.count (chId) != 0 ? "made" : "MISSING") << "\n";
            self->edit ([chId] (juce::var& S)
            {
                auto cell = model::cell (model::curPat (S), chId);
                juce::Array<juce::var> notes;
                for (int i = 0; i < 4; ++i)
                    notes.add (js::obj ({ { "p", 60 + i * 4 }, { "s", i * 4.0 }, { "l", 3.0 }, { "v", .8 } }));
                js::set (cell, "notes", notes);
            });
            self->selfTestPeak = 0;
            if (! self->live.isPlaying())
                self->togglePlay();
            juce::Timer::callAfterDelay (1500, [self, rep, chId]
            {
                if (self == nullptr)
                    return;
                *rep << "peak while playing: " << juce::String (self->selfTestPeak, 3) << "\n";
                self->togglePlay();
                // its window, and its state into the project
                self->showPluginWindow (chId);
                if (auto w = self->pluginWindows.find (chId); w != self->pluginWindows.end())
                {
                    juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-window.png"));
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (w->second->createComponentSnapshot (w->second->getLocalBounds()), out);
                    *rep << "window: " << w->second->getWidth() << " x " << w->second->getHeight() << "\n";
                }
                if (auto pv = self->pluginVoices.find (chId); pv != self->pluginVoices.end())
                    if (auto* p = pv->second->instance().getParameters()[0])
                        p->setValueNotifyingHost (.75f); // Level 1.5 of 0..2
                self->syncPluginStates();
                *rep << "state in the project: " << js::get (js::get (model::chan (self->state.project(), chId), "plug"), "state").toString().length() << " characters\n";
                // made again from the project (as when it is opened): the state comes back
                self->pluginKeyOf.clear(); // (the old instance is retired and freed here later, as when a channel goes)
                self->syncPlugins();
                if (auto pv = self->pluginVoices.find (chId); pv != self->pluginVoices.end())
                    *rep << "made again, Level: " << pv->second->instance().getParameters()[0]->getCurrentValueAsText() << " (set to 1.5)\n";
                self->pluginWindows.clear();
                // an effect on the synth's strip, and one on the master
                juce::String gainId;
                for (auto& d : self->pluginCatalog->effects())
                    if (d.name == "BB Test Gain")
                        gainId = d.createIdentifierString();
                self->addEffect (chId, gainId);
                // from the synth to the whole song as well, set alike: a knob in one turns in the other
                {
                    const auto uid = js::get (model::effectList (self->state.project(), chId)[0], "uid").toString();
                    const auto value = [self] (const juce::String& u) { return juce::String (self->fxSlots[u]->instance().getParameters()[0]->getValue(), 3); };
                    auto& gain = *self->fxSlots[uid]->instance().getParameters()[0];
                    const float was = gain.getValue();
                    gain.setValueNotifyingHost (.3f);
                    self->setEffectScope (uid, model::EffectScope::several, { chId, "master" }, true);
                    const auto other = js::get (model::effectList (self->state.project(), "master")[0], "uid").toString();
                    *rep << "on " << model::affectsText (self->state.project(), uid) << ": " << value (uid) << " and " << value (other);
                    gain.setValueNotifyingHost (.6f);
                    self->linkedFx.flushForTest();
                    *rep << ", turned to " << value (uid) << " and " << value (other);
                    self->fxSlots[other]->instance().getParameters()[0]->setValueNotifyingHost (was);
                    self->linkedFx.flushForTest();
                    *rep << ", and back from the other one " << value (uid) << " and " << value (other) << "\n";
                    const auto shot = [] (juce::Component& c, const juce::String& n)
                    {
                        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-" + n + ".png");
                        f.deleteFile();
                        juce::FileOutputStream out (f);
                        juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), out);
                    };
                    self->showEffectWindow (uid);
                    if (auto w = self->pluginWindows.find ("fx:" + uid); w != self->pluginWindows.end())
                        shot (*w->second->getContentComponent(), "effect");
                    auto a = self->scopeQuestion (chId, {}, { chId, "master" });
                    a.plugin = "BB Test Gain";
                    a.button = "OK";
                    auto one = a;
                    shot (*ui::makeEffectPlaces (one), "scope");
                    a.scope = model::EffectScope::several;
                    const auto panel = ui::makeEffectPlaces (a);
                    shot (*panel, "places");
                    self->pluginWindows.clear();
                    self->mixerView.setSize (1000, ui::MixerView::stripH + 24 + 352);
                    self->mixerView.select (chId);
                    shot (self->mixerView, "mixer");
                    self->mixerView.hoverForTest (uid);
                    shot (self->mixerView, "mixer-hover");
                    self->mixerView.hoverForTest ({});
                }
                // the synth with a mix of its own in the open pattern: the same plug-ins, set apart from here on; the synth itself set alike
                {
                    const auto sharedUid = js::get (model::effectList (self->state.project(), chId)[0], "uid").toString();
                    const auto before = self->fxSlots[sharedUid]->instance().getParameters()[0]->getValue();
                    self->giveOwnMix (chId, true);
                    const auto own = model::stripIn (self->state.project(), chId);
                    const auto ownUid = js::get (model::effectList (self->state.project(), own)[0], "uid").toString();
                    const auto value = [self] (const juce::String& u) { return juce::String (self->fxSlots[u]->instance().getParameters()[0]->getValue(), 3); };
                    *rep << "own mix, " << model::stripName (self->state.project(), own) << ": shared " << value (sharedUid) << ", its own " << value (ownUid);
                    self->fxSlots[ownUid]->instance().getParameters()[0]->setValueNotifyingHost (.9f);
                    self->linkedFx.flushForTest();
                    *rep << ", its own turned: shared " << value (sharedUid) << ", its own " << value (ownUid);
                    auto level = [self] (const juce::String& id) { return self->pluginVoices.count (id) != 0 ? self->pluginVoices[id]->instance().getParameters()[0] : nullptr; };
                    if (level (chId) != nullptr && level (own) != nullptr)
                    {
                        const float was = level (chId)->getValue();
                        level (chId)->setValueNotifyingHost (.4f);
                        self->linkedFx.flushForTest();
                        *rep << "; the synth in both: " << juce::String (level (chId)->getValue(), 3) << " and " << juce::String (level (own)->getValue(), 3);
                        level (chId)->setValueNotifyingHost (was);
                        self->linkedFx.flushForTest();
                    }
                    else
                        *rep << "; MISSING the second synth";
                    self->giveOwnMix (chId, false);
                    *rep << "; shared again: " << self->fxSlots.size() << " slots, " << self->pluginVoices.size() << " synth, " << juce::String (before, 3) << "\n";
                }
                *rep << "effects: " << self->fxSlots.size() << " slots made; the synth's strip has "
                     << js::get (model::chan (self->state.project(), chId), "fx").size() << ", the master " << js::get (self->state.project(), "masterFx").size() << "\n";
                // the mixer window reads the master meter too: closed while this measures
                if (self->workspace.layout().win ("mix").open)
                    self->workspace.toggle ("mix");
                self->selfTestPeak = 0;
                self->live.takeMeter ("master"); // (from now: the meter keeps the highest peak until read)
                self->togglePlay();
                juce::Timer::callAfterDelay (2600, [self, rep]
                {
                    if (self == nullptr)
                        return;
                    const auto m = self->live.takeMeter ("master");
                    *rep << "peak with the effects: " << juce::String (std::max (m.first, m.second), 3) << " (the master meter, every sample)\n";
                    self->togglePlay();
                    if (! self->workspace.layout().win ("mix").open)
                        self->workspace.toggle ("mix");
                    self->mixerView.refresh();
                    // export: the plug-ins' own copies, rendered offline into a WAV
                    {
                        const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-export.wav");
                        auto rp = self->makeRenderPlugins (48000);
                        double secs = 0;
                        const auto err = renderToFile (js::deepCopy (self->state.project()), "pattern", "wav", 48000, false, 192, wav, &secs, rp.first, rp.second);
                        float peak = 0;
                        juce::AudioFormatManager fm;
                        fm.registerBasicFormats();
                        if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav)); rd != nullptr)
                        {
                            juce::AudioBuffer<float> b (2, static_cast<int> (rd->lengthInSamples));
                            rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                            peak = b.getMagnitude (0, b.getNumSamples());
                        }
                        *rep << "export: " << (err.isEmpty() ? "written" : err) << ", " << juce::String (secs, 2) << " s, peak " << juce::String (peak, 3)
                             << " (" << (rp.first != nullptr ? rp.first->size() : 0) << " instrument, " << (rp.second != nullptr ? rp.second->size() : 0) << " strips with effects)\n";
                    }
                    // a lane for the synth's Level, and MIDI learn for it (a made-up controller, CC 21)
                    const auto chSel = js::get (self->state.project(), "sel").toString();
                    const int lanes0 = js::get (self->state.project(), "autos").size();
                    self->addPluginLane (chSel, "inst", 0, "Level", .75f);
                    *rep << "lane: " << lanes0 << " -> " << js::get (self->state.project(), "autos").size() << " ("
                         << model::autoName (self->state.project(), js::get (self->state.project(), "autos")[js::get (self->state.project(), "autos").size() - 1]) << ")\n";
                    self->learnPluginParam (chSel, "inst", 0, "Level");
                    const auto now = juce::Time::getMillisecondCounterHiRes();
                    self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::controllerEvent (1, 21, 10), now);
                    self->handleControls (self->liveMidi.takeControls()); // (the timer would)
                    auto* level = self->pluginFor (chSel, "inst")->getParameters()[0];
                    const auto before = level->getCurrentValueAsText();
                    self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::controllerEvent (1, 21, 20), now + 10);
                    self->handleControls (self->liveMidi.takeControls());
                    const auto low = level->getCurrentValueAsText(); // the knob is far below: soft takeover waits
                    for (int v : { 96, 110, 127 })
                    {
                        self->liveMidi.handle ("kbdA", "Keyboard A", juce::MidiMessage::controllerEvent (1, 21, v), now + 20 + v);
                        self->handleControls (self->liveMidi.takeControls());
                    }
                    *rep << "MIDI learn: " << self->midiMaps.size() << " mapping(s), the last for " << midi::label (self->state.project(), self->midiMaps.back().target)
                         << "; Level " << before << " -> " << low << " (knob low) -> " << level->getCurrentValueAsText() << " (knob up)\n";
                    self->midiMaps.pop_back(); // the self-test's own mapping goes, and your saved mappings are put back
                    self->saveMidiMaps();
                    // a plug-in this computer doesn't have: the channel stays, silent, its state kept
                    {
                        auto ch = model::chan (self->state.project(), js::get (self->state.project(), "sel").toString());
                        const auto st = js::get (js::get (ch, "plug"), "state").toString();
                        js::set (js::get (ch, "plug"), "id", "VST3-Not Here-00000000-00000000");
                        self->state.changed();
                        *rep << "missing plug-in: instance " << (self->pluginVoices.count (js::get (ch, "id").toString()) != 0 ? "STILL THERE" : "none")
                             << ", state kept " << (js::get (js::get (ch, "plug"), "state").toString() == st ? "yes" : "NO") << "\n";
                    }
                    juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-mixer.png"));
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (self->mixerView.createComponentSnapshot (self->mixerView.getLocalBounds()), out);
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-vst3-selftest.txt").replaceWithText (*rep);
                    juce::JUCEApplicationBase::quit();
                });
            });
        });
    }
    // Beatbench.exe --plugins-selftest <folder>: the VST3 plug-ins in the folder scanned into the self-test's own
    // catalogue (your settings and catalogue are untouched); Settings > Plug-ins pictured to
    // %TEMP%\beatbench-plugins-selftest.png, the report in beatbench-plugins-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--plugins-selftest"))
    {
        const auto cmd = juce::JUCEApplicationBase::getCommandLineParameterArray();
        const auto folder = cmd[cmd.indexOf ("--plugins-selftest") + 1];
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self, folder]
        {
            if (self == nullptr)
                return;
            const auto helper = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("bb-plugin-scan.exe");
            juce::Thread::launch ([self, folder, helper, cat = self->pluginCatalog]
            {
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                const int n = cat->rescan (helper, juce::StringArray (folder), true);
                const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
                juce::MessageManager::callAsync ([self, n, ms, cat]
                {
                    if (self == nullptr)
                        return;
                    juce::String r;
                    r << "helper next to the program: " << (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("bb-plugin-scan.exe").existsAsFile() ? "yes" : "no") << "\n";
                    r << n << " found in " << juce::String (ms / 1000, 1) << " s: ";
                    for (auto& d : cat->list().getTypes())
                        r << d.name << (d.isInstrument ? " (instrument) " : " (effect) ");
                    r << "\nbroken: ";
                    for (auto& [p, why] : cat->broken())
                        r << juce::File (p).getFileNameWithoutExtension() << " (" << why << ") ";
                    r << "\n";
                    self->pluginScanStatus = juce::String (n) + " plug-ins found, " + juce::String ((int) cat->broken().size()) + " broken";
                    self->settingsPanel.showSection ("plug");
                    self->settingsPanel.setVisible (true);
                    self->settingsPanel.toFront (false);
                    juce::Timer::callAfterDelay (500, [self, r]
                    {
                        if (self == nullptr)
                            return;
                        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
                        dir.getChildFile ("beatbench-plugins-selftest.txt").replaceWithText (r);
                        juce::FileOutputStream out (dir.getChildFile ("beatbench-plugins-selftest.png"));
                        out.setPosition (0);
                        out.truncate();
                        juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                        out.flush();
                        juce::JUCEApplicationBase::quit();
                    });
                });
            });
        });
    }
    // Beatbench.exe --rackscroll-selftest: 14 channels in a short rack scrolled to the end; a picture to
    // %TEMP%\beatbench-rackscroll.png (the last row above the inspector, no knobs over it)
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--rackscroll-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            if (! self->workspace.layout().win ("rack").open)
                self->workspace.toggle ("rack");
            self->edit ([] (juce::var& S)
            {
                auto* chans = js::get (S, "channels").getArray();
                while (chans->size() < 14)
                    chans->add (model::mkCh ("lead"));
            });
            self->rack.setSize (self->rack.getWidth(), 420);
            self->rack.scrollRows (100000);
            juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rackscroll.png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), out);
            out.flush();
            {
                // half a row further up: rows cut by the top bar and the inspector, knobs included
                self->rack.scrollRows (-17);
                juce::FileOutputStream half (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rackscroll-half.png"));
                half.setPosition (0);
                half.truncate();
                juce::PNGImageFormat().writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), half);
            }
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --rackerase-selftest: the first row's 16 steps lit, then a right-button press on step 1
    // and a drag to step 8 sent to the rack (its own handlers, no real mouse); report to
    // %TEMP%\beatbench-rackerase.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--rackerase-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            if (! self->workspace.layout().win ("rack").open)
                self->workspace.toggle ("rack");
            const auto id = js::get (js::get (self->state.project(), "channels")[0], "id").toString();
            self->edit ([id] (juce::var& S)
            {
                juce::Array<juce::var> on;
                for (int i = 0; i < 16; ++i)
                    on.add (1.0);
                js::set (model::cell (model::curPat (S), id), "steps", on);
            });
            self->rack.scrollRows (-100000);
            const auto lit = [self, id]
            {
                juce::String r;
                for (auto& v : *js::get (model::cell (model::curPat (self->state.project()), id), "steps").getArray())
                    r << (js::toNumber (v) > 0 ? "x" : "-");
                return r;
            };
            juce::String rep = "before: " + lit() + "\n";
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto rightBtn = juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier);
            const auto stepAt = [self] (int s) { return self->rack.stepCentreForTest (0, s).toFloat(); };
            const auto ev = [&] (juce::Point<float> p, bool dragged)
            {
                return juce::MouseEvent (src, p, rightBtn, 1.0f, 0, 0, 0, 0, &self->rack, &self->rack, juce::Time::getCurrentTime(), stepAt (0), juce::Time::getCurrentTime(), 1, dragged);
            };
            self->rack.mouseDown (ev (stepAt (0), false));
            for (int s = 1; s < 8; ++s)
                self->rack.mouseDrag (ev (stepAt (s), true));
            self->rack.mouseUp (ev (stepAt (7), true));
            rep << "after a right-drag over steps 1-8: " << lit() << "\n";
            // a fast stroke: one jump from step 1 to step 16, then down into the second row
            const auto id2 = js::get (js::get (self->state.project(), "channels")[1], "id").toString();
            self->edit ([id, id2] (juce::var& S)
            {
                for (auto c : { id, id2 })
                {
                    juce::Array<juce::var> on;
                    for (int i = 0; i < 16; ++i)
                        on.add (1.0);
                    js::set (model::cell (model::curPat (S), c), "steps", on);
                }
            });
            const auto lit2 = [self, id2]
            {
                juce::String r;
                for (auto& v : *js::get (model::cell (model::curPat (self->state.project()), id2), "steps").getArray())
                    r << (js::toNumber (v) > 0 ? "x" : "-");
                return r;
            };
            self->rack.mouseDown (ev (stepAt (0), false));
            self->rack.mouseDrag (ev (stepAt (15), true));
            self->rack.mouseDrag (ev (self->rack.stepCentreForTest (1, 15).toFloat(), true));
            self->rack.mouseDrag (ev (self->rack.stepCentreForTest (1, 8).toFloat(), true));
            self->rack.mouseUp (ev (self->rack.stepCentreForTest (1, 8).toFloat(), true));
            rep << "one jump across row 1, then back along row 2 to step 9: " << lit() << " / " << lit2() << "\n";
            {
                // a right-drag that starts in empty space (to the right of row 2's steps) and sweeps left
                // over the row: it erases what it passes
                self->edit ([id2] (juce::var& S)
                {
                    juce::Array<juce::var> on;
                    for (int i = 0; i < 16; ++i)
                        on.add (1.0);
                    js::set (model::cell (model::curPat (S), id2), "steps", on);
                });
                const auto from = self->rack.stepCentreForTest (1, 15).toFloat() + juce::Point<float> (70, 0);
                self->rack.mouseDown (ev (from, false));
                self->rack.mouseDrag (ev (self->rack.stepCentreForTest (1, 4).toFloat(), true));
                self->rack.mouseUp (ev (self->rack.stepCentreForTest (1, 4).toFloat(), true));
                rep << "a right-drag from the empty space right of row 2, left to step 5: " << lit2() << "\n";
            }
            // the middle button drags the views
            const auto mid = juce::ModifierKeys (juce::ModifierKeys::middleButtonModifier);
            const auto mev = [&] (juce::Component* c, juce::Point<float> at, juce::Point<float> down, bool dragged)
            {
                return juce::MouseEvent (src, at, mid, 1.0f, 0, 0, 0, 0, c, c, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, dragged);
            };
            self->edit ([] (juce::var& S)
            {
                auto* chans = js::get (S, "channels").getArray();
                while (chans->size() < 20)
                    chans->add (model::mkCh ("lead"));
            });
            const int y0 = self->rack.stepCentreForTest (0, 0).y;
            self->rack.mouseDown (mev (&self->rack, { 400, 300 }, { 400, 300 }, false));
            self->rack.mouseDrag (mev (&self->rack, { 400, 200 }, { 400, 300 }, true));
            self->rack.mouseUp (mev (&self->rack, { 400, 200 }, { 400, 300 }, true));
            rep << "rack middle-drag up 100: rows moved " << (y0 - self->rack.stepCentreForTest (0, 0).y) << " px\n";
            if (! self->workspace.layout().win ("list").open)
                self->workspace.toggle ("list");
            const double v0 = self->playlist.viewStart();
            self->playlist.mouseDown (mev (&self->playlist, { 600, 200 }, { 600, 200 }, false));
            self->playlist.mouseDrag (mev (&self->playlist, { 400, 200 }, { 600, 200 }, true));
            self->playlist.mouseUp (mev (&self->playlist, { 400, 200 }, { 600, 200 }, true));
            rep << "playlist middle-drag left 200: view from step " << juce::String (v0, 1) << " to " << juce::String (self->playlist.viewStart(), 1) << "\n";
            // a double-click on a name opens where its sound is made
            {
                for (auto w : { "roll", "smp" })
                    if (self->workspace.layout().win (w).open)
                        self->workspace.toggle (w);
                const auto chans = js::get (self->state.project(), "channels");
                int synthRow = -1, smpRow = -1;
                for (int i = 0; i < chans.size(); ++i)
                {
                    const auto ty = js::get (chans[i], "type").toString();
                    if (ty != "sampler" && ty != "vocal" && ty != "audio" && ty != "vst3" && synthRow < 0) synthRow = i;
                    if (ty == "sampler" && smpRow < 0) smpRow = i;
                }
                const auto dbl = [&] (int row)
                {
                    const auto c = self->rack.nameCentreForTest (row);
                    const juce::MouseEvent me (juce::Desktop::getInstance().getMainMouseSource(), c.toFloat(), juce::ModifierKeys(), 0, 0, 0, 0, 0, &self->rack, &self->rack,
                                               juce::Time::getCurrentTime(), c.toFloat(), juce::Time::getCurrentTime(), 2, false);
                    self->rack.mouseDoubleClick (me);
                };
                if (synthRow >= 0)
                    dbl (synthRow);
                rep << "double-click an instrument's name: piano roll " << (self->workspace.layout().win ("roll").open ? "open" : "closed");
                if (smpRow >= 0)
                {
                    dbl (smpRow);
                    rep << ", a sampler's name: sampler " << (self->workspace.layout().win ("smp").open ? "open" : "closed");
                }
                rep << " (synth row " << synthRow << ", sampler row " << smpRow << ")\n";
            }
            {
                // Shift-click a name: the range from the selected channel
                const auto chans = js::get (self->state.project(), "channels");
                js::set (self->state.project(), "sel", js::get (chans[0], "id"));
                const auto c = self->rack.nameCentreForTest (3);
                self->rack.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), c.toFloat(),
                                                        juce::ModifierKeys (juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
                                                        &self->rack, &self->rack, juce::Time::getCurrentTime(), c.toFloat(), juce::Time::getCurrentTime(), 1, false));
                rep << "Shift-click the 4th name with the 1st selected: picked " << static_cast<int> (self->rack.picked.size()) << "\n";
                self->rack.picked.clear();
            }
            {
                // the hint: a step's own, then the rack's guide over empty space
                self->workspace.show ("rack");
                const auto at = [self] (juce::Point<int> c) {
                    self->rack.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), c.toFloat(), juce::ModifierKeys(), 0, 0, 0, 0, 0, &self->rack,
                                                            &self->rack, juce::Time::getCurrentTime(), c.toFloat(), juce::Time::getCurrentTime(), 0, false));
                    return self->toolbar.hintText().substring (0, 40);
                };
                int row = 0; // (an earlier step of this test panned the rows: the first one in view)
                while (row < 30 && self->rack.stepCentreForTest (row, 0).y < 60)
                    ++row;
                const auto onStep = at (self->rack.stepCentreForTest (row, 0));
                const auto empty = at ({ self->rack.getWidth() - 4, self->rack.getHeight() / 2 });
                rep << "hint over a step: \"" << onStep << "...\"; over empty space: \"" << empty << "...\"\n";
                int shown = 0;
                for (auto* c : self->rack.getChildren())
                    if (auto* k = dynamic_cast<ui::Knob*> (c); k != nullptr && shown < 4)
                    {
                        rep << "  knob hint: " << k->getTooltip() << "\n";
                        ++shown;
                    }
            }
            {
                // a window dragged by its title bar follows the mouse exactly, and snaps to the workspace's
                // left edge with no gap (the user saw it jump and stop short)
                self->workspace.show ("rack");
                const double worst = self->workspace.dragTitleForTest ("rack", 300, 40, true); // Alt: no snapping on the way
                const double worst2 = self->workspace.dragTitleForTest ("rack", 5, 40); // within snapping distance of the edge
                rep << "drag the rack by its title: furthest from the mouse " << worst << " px, then " << worst2 << " px; let go near the left edge: x = "
                    << self->workspace.layout().win ("rack").x << "\n";
                const auto& lw = self->workspace.layout().win ("list");
                const int trackList = static_cast<int> ((lw.max ? 0.0 : lw.x) + 1 + ui::Playlist::TLW);
                self->workspace.dragTitleForTest ("rack", trackList + 7, 30);
                rep << "let go 7 px right of the playlist's track list (x " << trackList << "): rack x = " << self->workspace.layout().win ("rack").x << "\n";
            }
            {
                // several channels copied and pasted at once (rack.js copyCells / pasteCells): the first two
                // channels' cells onto the next two
                auto& rk = self->rack;
                const auto chans = js::get (self->state.project(), "channels");
                const auto cellJson = [self] (const juce::var& c) { return js::toJson (model::cell (model::curPat (self->state.project()), js::get (c, "id").toString())); };
                rk.picked = { js::get (chans[0], "id").toString(), js::get (chans[1], "id").toString() };
                rk.handleKey (juce::KeyPress ('C', juce::ModifierKeys::commandModifier, 'c'));
                rk.picked = { js::get (chans[2], "id").toString(), js::get (chans[3], "id").toString() };
                rk.handleKey (juce::KeyPress ('V', juce::ModifierKeys::commandModifier, 'v'));
                const bool same = cellJson (chans[0]) == cellJson (chans[2]) && cellJson (chans[1]) == cellJson (chans[3]);
                self->undo (false);
                rk.picked.clear();
                rep << "copy two channels' steps onto two others: " << (same ? "the same" : "DIFFERENT") << "\n";
            }
            {
                // the inspector's arrows: the next sound of its category, then back with one undo
                const auto c0 = js::get (self->state.project(), "channels")[0];
                js::set (self->state.project(), "sel", js::get (c0, "id"));
                self->state.changed();
                const auto before = js::get (c0, "type").toString();
                self->rack.stepSoundForTest (1);
                const auto after = js::get (model::chan (self->state.project(), js::get (c0, "id")), "type").toString();
                self->undo (false);
                rep << "sound arrow: " << before << " -> " << after << ", undo -> " << js::get (model::chan (self->state.project(), js::get (c0, "id")), "type").toString() << "\n";
            }
            // several channels: Ctrl A picks them all, Delete removes them in one undo step
            const int before = js::get (self->state.project(), "channels").size();
            self->rack.handleKey (juce::KeyPress ('A', juce::ModifierKeys::commandModifier, 'a'));
            const int pickedN = static_cast<int> (self->rack.picked.size());
            self->rack.handleKey (juce::KeyPress (juce::KeyPress::deleteKey));
            const int after = js::get (self->state.project(), "channels").size();
            {
                // the empty rack and the playlist with its clips gone: their hints
                juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rack-empty.png"));
                o.setPosition (0);
                o.truncate();
                juce::PNGImageFormat().writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), o);
            }
            self->undo (false);
            {
                self->state.commit();
                if (auto* cl = js::get (self->state.project(), "clips").getArray())
                    cl->clear();
                self->state.changed();
                juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-list-empty.png"));
                o.setPosition (0);
                o.truncate();
                juce::PNGImageFormat().writeImageToStream (self->playlist.createComponentSnapshot (self->playlist.getLocalBounds()), o);
                self->undo (false);
            }
            rep << "Ctrl+A picked " << pickedN << " of " << before << "; Delete left " << after << "; one Undo brings back " << js::get (self->state.project(), "channels").size() << "\n";
 // a pattern clip with no off, sliced: both halves keep real numbers (list.js (k.off || 0))
            {
                auto* cl = js::get (self->state.project(), "clips").getArray();
                juce::var k;
                for (auto& c : *cl)
                    if (! js::truthy (js::get (c, "a")) && js::isNullish (js::get (c, "off")) && model::clipLen (self->state.project(), c) >= 2)
                        k = c;
                if (js::truthy (k))
                {
                    const double s0 = js::toNumber (k, "s");
                    self->playlist.sliceForTest (k, s0 + 1);
                    bool finite = true;
                    for (auto& c : *cl)
                        if (js::has (c, "off"))
                            finite = finite && std::isfinite (js::toNumber (c, "off"));
                    rep << "slice a clip without off at its 2nd step: every clip's off a real number: " << (finite ? "yes" : "NO") << "; json " << (model::projectToJson (self->state.project()).contains ("NaN") ? "has NaN" : "clean") << "\n";
                    self->undo (false);
                }
                else
                    rep << "slice test: no clip without off found\n";
            }
            {
                // deleting a pattern takes its clips too and is one undo step; the last one stays
                juce::StringArray said;
                const auto keepT = self->rack.onToast, keepN = self->rack.onNote;
                self->rack.onToast = self->rack.onNote = [&said] (const juce::String& t) { said.add (t); };
                auto& S = self->state.project();
                const int p0 = js::get (S, "patterns").size(), k0 = js::get (S, "clips").size();
                self->rack.deletePattern (js::get (S, "cur").toString());
                const int p1 = js::get (S, "patterns").size(), k1 = js::get (S, "clips").size();
                self->undo (false);
                const int p2 = js::get (self->state.project(), "patterns").size(), k2 = js::get (self->state.project(), "clips").size();
                // only one left: refused
                self->state.commit();
                auto* pats = js::get (self->state.project(), "patterns").getArray();
                while (pats->size() > 1)
                    pats->remove (pats->size() - 1);
                js::set (self->state.project(), "cur", js::get (pats->getReference (0), "id"));
                self->state.changed();
                self->rack.deletePattern (js::get (self->state.project(), "cur").toString());
                const int p3 = js::get (self->state.project(), "patterns").size();
                self->undo (false);
                rep << "delete pattern: patterns " << p0 << " -> " << p1 << ", clips " << k0 << " -> " << k1 << "; undo: " << p2 << ", " << k2
                    << "; the only one: " << p3 << " left; said: " << said.joinIntoString (" | ") << "\n";
                self->rack.onToast = keepT;
                self->rack.onNote = keepN;
            }
            self->updateTitle();
            rep << "window title after the edits: " << self->getTopLevelComponent()->getName() << "\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rackerase.txt").replaceWithText (rep);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --audiotrack-selftest: an audio track on Input 2, armed: its input reaches its strip;
    // Record records a take onto it (mono), then in stereo; report to %TEMP%\beatbench-audiotrack.txt.
    // (The takes go to the self-test's own folder.)
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--audiotrack-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            auto rep = std::make_shared<juce::String>();
            juce::String id;
            self->edit ([&id] (juce::var& S)
            {
                for (auto& c : *js::get (S, "channels").getArray())
                    js::set (c, "mute", true);
                js::set (S, "mode", "pattern");
                auto ch = model::mkAudio ("Guitar");
                js::set (ch, "input", "2");
                js::set (ch, "arm", true);
                js::get (S, "channels").getArray()->add (ch);
                id = js::get (ch, "id").toString();
            });
            self->syncArm();
            if (self->workspace.layout().win ("mix").open)
                self->workspace.toggle ("mix"); // (the mixer reads the meters too)
            self->live.takeMeter (id);
            juce::Timer::callAfterDelay (1000, [self, rep, id]
            {
                if (self == nullptr)
                    return;
                const auto m = self->live.takeMeter (id);
                *rep << "armed on Input 2: its strip hears " << juce::String (juce::Decibels::gainToDecibels (std::max (m.first, m.second), -120.0f), 1) << " dB\n";
                const int takes0 = js::get (self->state.project(), "takes").size();
                self->toggleRecord();
                *rep << "recording: " << (self->vocalRecording ? "yes" : "no") << ", input " << self->vrec.input << "\n";
                const int wait = static_cast<int> (self->countInMs()) + 2500;
                juce::Timer::callAfterDelay (wait, [self, rep, id, takes0]
                {
                    if (self == nullptr)
                        return;
                    self->toggleRecord();
                    const auto& S = self->state.project();
                    const int n = js::get (S, "takes").size();
                    *rep << "takes " << takes0 << " -> " << n;
                    if (n > takes0)
                    {
                        const auto t = js::get (S, "takes")[n - 1];
                        const auto a = vocals::TakeStore::shared().find (js::get (t, "id").toString());
                        *rep << ", on " << js::get (model::chan (S, js::get (t, "ch").toString()), "name").toString() << ", " << juce::String (js::toNumber (js::get (t, "dur")), 2)
                             << " s, right side " << (a != nullptr && ! a->right.empty() ? "yes" : "no");
                    }
                    *rep << "\n";
                    // stereo
                    self->edit ([id] (juce::var& P) { js::set (model::chan (P, id), "input", "stereo"); });
                    self->toggleRecord();
                    juce::Timer::callAfterDelay (static_cast<int> (self->countInMs()) + 2500, [self, rep, n]
                    {
                        if (self == nullptr)
                            return;
                        self->toggleRecord();
                        const auto& S2 = self->state.project();
                        const int n2 = js::get (S2, "takes").size();
                        *rep << "stereo: takes " << n << " -> " << n2;
                        if (n2 > n)
                        {
                            const auto a = vocals::TakeStore::shared().find (js::get (js::get (S2, "takes")[n2 - 1], "id").toString());
                            *rep << ", right side " << (a != nullptr && ! a->right.empty() ? "yes (" + juce::String ((int) a->right.size()) + " samples)" : juce::String ("no"));
                        }
                        *rep << "\n";
                        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-audiotrack.txt").replaceWithText (*rep);
                        if (! self->workspace.layout().win ("rack").open)
                            self->workspace.toggle ("rack");
                        self->rack.scrollRows (100000);
                        juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-audiotrack.png"));
                        out.setPosition (0);
                        out.truncate();
                        juce::PNGImageFormat().writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), out);
                        out.flush();
                        juce::JUCEApplicationBase::quit();
                    });
                });
            });
        });
    }
    // Beatbench.exe --drop-selftest: what the browser's drags do when they land (no mouse: the drop
    // handlers are called as JUCE would): a sound on empty rack space and on a channel; a sound from My
    // sounds (a 220 Hz tone, in the self-test's own My sounds) on the rack and on a channel, with "Find
    // the note of new samplers" on (your setting is put back); a pattern on the playlist.
    // Report: %TEMP%\beatbench-drop-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--drop-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            for (auto w : { "rack", "list" })
                if (! self->workspace.layout().win (w).open)
                    self->workspace.toggle (w);
            auto rep = std::make_shared<juce::String>();
            const auto oldRoot = self->settings.get ("smpRoot");
            self->settings.set ("smpRoot", true);
            using SD = juce::DragAndDropTarget::SourceDetails;
            const auto& cat = model::SoundCatalog::builtIn();
            const auto kick = cat.inCategory ("Kicks").front()->id, lead = cat.inCategory ("Leads").front()->id;
            const auto chans = [self] { return js::get (self->state.project(), "channels").size(); };
            const auto rowPoint = [] (int i) { return juce::Point<int> (60, ui::ChannelRack::barHeight + 6 + i * ui::ChannelRack::rowHeight + ui::ChannelRack::rowHeight / 2); };
            // 1. a sound on empty space: a channel
            const int n0 = chans();
            self->rack.itemDropped (SD (juce::String ("snd:") + kick, &self->browser, { 60, 10 }));
            *rep << "sound on empty space: channels " << n0 << " -> " << chans() << ", new: " << js::get (js::get (self->state.project(), "channels")[chans() - 1], "name").toString() << "\n";
            // 2. a sound on the first channel: its sound changes, notes and mix stay
            const auto first = js::get (self->state.project(), "channels")[0];
            const auto before = js::get (first, "name").toString() + " (" + js::get (first, "type").toString() + ")";
            self->rack.itemDropped (SD (juce::String ("snd:") + lead, &self->browser, rowPoint (0)));
            const auto after = js::get (self->state.project(), "channels")[0];
            *rep << "sound on channel 1: " << before << " -> " << js::get (after, "name").toString() << " (" << js::get (after, "type").toString() << ")\n";
            // 3. a sound from My sounds: a 220 Hz tone (A3) in the self-test's own store and library
            std::vector<float> tone (66150);
            for (size_t i = 0; i < tone.size(); ++i)
                tone[i] = .5f * static_cast<float> (std::sin (2 * juce::MathConstants<double>::pi * 220 * static_cast<double> (i) / 44100) * std::min (1.0, (tone.size() - i) / 2000.0));
            const auto sid = sampler::SampleStore::shared().store ({ tone }, 44100, "Test tone");
            self->library.addItem (sid, "Test tone", {}, 1.5, 1);
            juce::String itemId;
            for (auto* it : self->library.items ({}))
                if (it->sid == sid)
                    itemId = it->id;
            const int n1 = chans();
            self->rack.itemDropped (SD ("lib:" + itemId, &self->browser, { 60, 10 }));
            const auto newId = js::get (js::get (self->state.project(), "channels")[chans() - 1], "id").toString();
            *rep << "My sounds on empty space: channels " << n1 << " -> " << chans() << "\n";
            // ... and onto the second channel
            const auto secondId = js::get (js::get (self->state.project(), "channels")[1], "id").toString();
            self->rack.itemDropped (SD ("lib:" + itemId, &self->browser, rowPoint (1)));
            // 4. a pattern on the playlist
            const int clips0 = js::get (self->state.project(), "clips").size();
            const auto patId = js::get (js::get (self->state.project(), "patterns")[1], "id").toString();
            self->playlist.placePattern (patId, { ui::Playlist::TLW + 200, ui::Playlist::RU + 10 });
            *rep << "pattern on the playlist: clips " << clips0 << " -> " << js::get (self->state.project(), "clips").size()
                 << ", current pattern " << (js::get (self->state.project(), "cur").toString() == patId ? "is the dropped one" : "unchanged") << "\n";
            // the notes are found off the message thread: look a little later
            juce::Timer::callAfterDelay (2500, [self, rep, newId, secondId, oldRoot]
            {
                if (self == nullptr)
                    return;
                for (auto& [what, id] : { std::pair<juce::String, juce::String> { "new sampler", newId }, { "channel 2", secondId } })
                {
                    const auto c = model::chan (self->state.project(), id);
                    const auto smp = js::get (c, "smp");
                    *rep << what << ": " << js::get (c, "type").toString() << ", name " << js::get (c, "name").toString() << ", root " << js::get (smp, "root").toString()
                         << " fine " << js::get (smp, "fine").toString() << " (220 Hz is A3 = 57)\n";
                }
                self->settings.set ("smpRoot", oldRoot);
                *rep << "smpRoot put back: " << self->settings.get ("smpRoot").toString() << "\n";
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-drop-selftest.txt").replaceWithText (*rep);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --frame-selftest: UI frame times (plan: performance pass): the playlist, channel rack and
    // mixer open while the song plays; 40 whole-window paints timed; report to %TEMP%\beatbench-frame-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--frame-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            // --size 1280x720: the window at that size (a laptop's screen)
            const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
            if (const int i = args.indexOf ("--size"); i >= 0 && i + 1 < args.size())
                if (auto* top = self->getTopLevelComponent())
                    top->setSize (args[i + 1].upToFirstOccurrenceOf ("x", false, true).getIntValue(), args[i + 1].fromFirstOccurrenceOf ("x", false, true).getIntValue());
            for (auto w : { "list", "rack", "mix" })
                if (! self->workspace.layout().win (w).open)
                    self->workspace.toggle (w);
            if (! self->live.isPlaying())
                self->togglePlay();
            juce::Timer::callAfterDelay (1000, [self]
            {
                if (self == nullptr)
                    return;
                std::vector<double> ms;
                juce::Image img (juce::Image::ARGB, self->getWidth(), self->getHeight(), true);
                for (int i = 0; i < 40; ++i)
                {
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    {
                        juce::Graphics g (img);
                        self->paintEntireComponent (g, false);
                    }
                    ms.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000);
                }
                std::sort (ms.begin(), ms.end());
                double sum = 0;
                for (auto v : ms)
                    sum += v;
                const auto r = "window " + juce::String (self->getWidth()) + " x " + juce::String (self->getHeight()) + ", whole-window paint: average "
                             + juce::String (sum / ms.size(), 2) + " ms, median " + juce::String (ms[ms.size() / 2], 2) + " ms, worst " + juce::String (ms.back(), 2)
                             + " ms (60 frames a second allow 16.7 ms)\n";
                // each part on its own (where the time goes)
                juce::String parts;
                for (auto [name, comp] : std::vector<std::pair<const char*, juce::Component*>> { { "toolbar", &self->toolbar }, { "browser", &self->browser },
                                                                                               { "assistant", &self->assistant }, { "playlist", &self->playlist },
                                                                                               { "rack", &self->rack }, { "mixer", &self->mixerView } })
                {
                    if (comp->getWidth() <= 0 || ! comp->isShowing())
                        continue;
                    juce::Image pi (juce::Image::ARGB, comp->getWidth(), comp->getHeight(), true);
                    double tot = 0;
                    for (int i = 0; i < 20; ++i)
                    {
                        const auto t0 = juce::Time::getHighResolutionTicks();
                        juce::Graphics pg (pi);
                        comp->paintEntireComponent (pg, false);
                        tot += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000;
                    }
                    parts << "  " << name << " " << comp->getWidth() << "x" << comp->getHeight() << ": " << juce::String (tot / 20, 2) << " ms\n";
                }
                const double songNow = self->live.currentStep();
                self->rack.setPlayStep (true, songNow);
                self->roll.setPlayPos (true, songNow, false);
                parts << "at song step " << juce::String (songNow, 2) << " (mode " << js::get (self->state.project(), "mode").toString() << "): rack step " << self->rack.nowStep
                      << ", roll playhead " << juce::String (self->roll.playPos, 2) << "\n";
                const auto r2 = r + parts;
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-frame-selftest.txt").replaceWithText (r2);
                {
                    // and the picture it painted (the whole window: for design checks)
                    juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-frame.png"));
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (img, out);
                }
                // the roll's playhead dragged to step 2 of its pattern: playback carries on from there
                {
                    auto& rl = self->roll;
                    rl.setBounds (0, 0, 900, 500); // (its window may be closed: give it a size to click in)
                    const auto ev = [&rl] (float x, int clicks) {
                        const juce::Point<float> p (x, 60);
                        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0,
                                                 &rl, &rl, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), clicks, false);
                    };
                    const double before = self->live.currentStep();
                    rl.setPlayPos (true, before, false);
                    const float x0 = static_cast<float> (ui::PianoRoll::KW + rl.playPos * rl.stepWidthForTest() - rl.scrollXForTest());
                    const float x2 = static_cast<float> (ui::PianoRoll::KW + 2.5 * rl.stepWidthForTest() - rl.scrollXForTest());
                    rl.mouseDown (ev (x0, 1));
                    const bool held = rl.phHeld >= 0;
                    rl.mouseDrag (ev (x2, 1));
                    rl.mouseUp (ev (x2, 1));
                    juce::Timer::callAfterDelay (250, [self, before, held, r2]
                    {
                        if (self == nullptr)
                            return;
                        const double after = self->live.currentStep();
                        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-frame-selftest.txt")
                            .replaceWithText (r2 + "roll playhead drag: held " + juce::String (held ? "yes" : "no") + ", song step " + juce::String (before, 2) + " -> "
                                              + juce::String (after, 2) + " (pattern step " + juce::String (model::localPos (self->state.project(), after), 2) + ", aimed at 2.5 + 0.25 s)\n");
                        if (self->live.isPlaying())
                            self->togglePlay();
                        juce::JUCEApplicationBase::quit();
                    });
                    return;
                }
            });
        });
    }
    // Beatbench.exe --startup-selftest: the time the window is up and the message loop runs (Unix ms), for the
    // caller to compare with the process's start; %TEMP%\beatbench-startup.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--startup-selftest"))
    {
        juce::Timer::callAfterDelay (1000, []
        {
            app::startupMark ("a second later");
            juce::String t;
            for (auto& [name, ms] : app::startupMarks())
                t << ms << " " << name << "\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-startup.txt").replaceWithText (t);
            juce::Timer::callAfterDelay (300, [] { juce::JUCEApplicationBase::quit(); });
        });
    }
    // Beatbench.exe --idle-selftest [--playing]: the playlist, rack and mixer open, nothing happens for 8 s (or
    // the song plays), then it quits: for measuring the CPU it takes while idle
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--idle-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (500, [self]
        {
            if (self == nullptr)
                return;
            for (auto w : { "list", "rack", "mix" })
                self->workspace.show (w);
            if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--playing") && ! self->live.isPlaying())
                self->togglePlay();
        });
        // when not playing: idle by 5.5 s; a live note then must sound at once (the mixer wakes)
        juce::Timer::callAfterDelay (5500, [self]
        {
            if (self == nullptr || self->live.isPlaying())
                return;
            const bool wasIdle = self->live.isIdle();
            self->selfTestPeak = 0;
            const auto now = juce::Time::getMillisecondCounterHiRes();
            self->liveMidi.handle ("kbdIdle", "Keyboard", juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), now);
            juce::Timer::callAfterDelay (100, [self, wasIdle]
            {
                if (self == nullptr)
                    return;
                const float p100 = self->selfTestPeak;
                juce::Timer::callAfterDelay (200, [self, wasIdle, p100]
                {
                    if (self == nullptr)
                        return;
                    self->liveMidi.handle ("kbdIdle", "Keyboard", juce::MidiMessage::noteOff (1, 60), juce::Time::getMillisecondCounterHiRes());
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-idle.txt")
                        .replaceWithText ("idle before the note: " + juce::String (wasIdle ? "yes" : "no") + "\nlive note peak after 0.1 s: " + juce::String (p100, 3)
                                          + ", after 0.3 s: " + juce::String (self->selfTestPeak, 3) + "\n");
                });
            });
        });
        juce::Timer::callAfterDelay (8500, [] { juce::JUCEApplicationBase::quit(); });
    }
    // Beatbench.exe --pan-selftest: middle-drags of 300 events in the playlist, rack and piano roll (handler
    // time per event, then one paint), and the app-wide pan on a scrolling panel; %TEMP%\beatbench-pan.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--pan-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            for (auto w : { "list", "rack", "roll", "sc" })
                self->workspace.show (w);
            juce::String rep;
            const auto ev = [] (juce::Component& c, juce::Point<int> p, bool middle)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(),
                                         middle ? juce::ModifierKeys (juce::ModifierKeys::middleButtonModifier) : juce::ModifierKeys(), 0, 0, 0, 0, 0, &c, &c,
                                         juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false);
            };
            for (auto [name, comp] : std::vector<std::pair<const char*, juce::Component*>> { { "playlist", &self->playlist }, { "channel rack", &self->rack }, { "piano roll", &self->roll } })
            {
                auto& c = *comp;
                const juce::Point<int> p0 (c.getWidth() / 2, c.getHeight() / 2);
                c.mouseDown (ev (c, p0, true));
                const auto t0 = juce::Time::getHighResolutionTicks();
                for (int i = 1; i <= 300; ++i)
                    c.mouseDrag (ev (c, p0 + juce::Point<int> (-(i % 120), -(i % 90)), true));
                const double perEvent = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000 / 300;
                c.mouseUp (ev (c, p0, false));
                juce::Image img (juce::Image::ARGB, std::max (1, c.getWidth()), std::max (1, c.getHeight()), true);
                const auto t1 = juce::Time::getHighResolutionTicks();
                {
                    juce::Graphics g (img);
                    c.paintEntireComponent (g, false);
                }
                rep << name << ": " << juce::String (perEvent * 1000, 0) << " us per drag event, a paint " << juce::String (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t1) * 1000, 2) << " ms\n";
            }
            {
                // painting and erasing steps: 300 drag events along the first row, there and back
                auto& rk = self->rack;
                rk.scrollRows (-100000);
                const auto a0 = rk.stepCentreForTest (0, 0), a15 = rk.stepCentreForTest (0, 15);
                const auto stroke = [&] (bool erase)
                {
                    const auto mods = juce::ModifierKeys (erase ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier);
                    const auto mk = [&rk, mods] (juce::Point<int> p) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), mods, 0, 0, 0, 0, 0, &rk, &rk,
                                                                                                juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false); };
                    rk.mouseDown (mk (a0));
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    for (int i = 1; i <= 300; ++i)
                        rk.mouseDrag (mk (a0 + (a15 - a0) * i / 300));
                    const double per = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1e6 / 300;
                    rk.mouseUp (mk (a15));
                    return per;
                };
                const double erase = stroke (true), paint = stroke (false);
                juce::String row;
                for (auto& v : *js::get (model::cell (model::curPat (self->state.project()), js::get (js::get (self->state.project(), "channels")[0], "id").toString()), "steps").getArray())
                    row << (js::toNumber (v) > 0 ? "x" : "-");
                rep << "rack strokes over 16 steps: erase " << juce::String (erase, 1) << " us per event, paint " << juce::String (paint, 1) << " us per event; the row after painting: " << row << "\n";
            }
            {
                // resizing a window by its right edge: the work each mouse step does (a frame allows 16.7 ms)
                self->workspace.show ("rack");
                const double grow = self->workspace.resizeForTest ("rack", 120, 60), shrink = self->workspace.resizeForTest ("rack", -120, 60);
                rep << "resize the rack by its right edge: " << juce::String (grow, 2) << " ms per step growing, " << juce::String (shrink, 2) << " ms shrinking\n";
            }
            // a scrolling panel moved by the app-wide pan: the sidechain window's side list
            std::function<juce::Viewport* (juce::Component&)> findView = [&findView] (juce::Component& c) -> juce::Viewport*
            {
                if (auto* v = dynamic_cast<juce::Viewport*> (&c); v != nullptr && v->getViewedComponent() != nullptr && v->getViewedComponent()->getHeight() > v->getHeight())
                    return v;
                for (auto* k : c.getChildren())
                    if (auto* v = findView (*k))
                        return v;
                return nullptr;
            };
            if (auto* v = findView (self->sidechainView))
            {
                auto& inner = *v->getViewedComponent();
                const int y0 = v->getViewPositionY();
                const juce::Point<int> p (10, y0 + 10);
                self->viewportPan.mouseDown (ev (inner, p, true));
                self->viewportPan.mouseDrag (ev (inner, p - juce::Point<int> (0, 60), true));
                self->viewportPan.mouseUp (ev (inner, p, false));
                rep << "sidechain panel: middle-drag up 60 moved its view from " << y0 << " to " << v->getViewPositionY() << "\n";
            }
            else
                rep << "sidechain panel: no scrolling panel found\n";
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-pan.txt").replaceWithText (rep);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --settings-selftest: pictures of the settings window (sections and a search) for design
    // checks: %TEMP%\beatbench-settings-<name>.png
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--settings-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            self->showSettings();
            const auto shot = [self] (const juce::String& name)
            {
                juce::FileOutputStream o (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-settings-" + name + ".png"));
                o.setPosition (0);
                o.truncate();
                juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), o);
            };
            for (auto id : { "ui", "audio", "rec", "edit", "store" })
            {
                self->settingsPanel.showSection (id);
                shot (id);
            }
            self->settingsPanel.searchForTest ("midi");
            shot ("search");
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --crash-selftest: crashes on purpose, to check the crash log and dump (%TEMP%\beatbench-crash.*)
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--crash-selftest"))
        juce::Timer::callAfterDelay (1000, []
        {
            volatile int* nowhere = nullptr;
            *nowhere = 1;
        });
    // Beatbench.exe --sounds-selftest: the browser's All / Synthetic / Organic switch: what each lists, a search in
    // each, with pictures (%TEMP%\\beatbench-sounds-*.png); report: beatbench-sounds-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--sounds-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            const auto& cat = model::SoundCatalog::builtIn();
            auto& b = self->browser;
            juce::StringArray every;
            for (auto& c : cat.categories())
                every.add (c.name);
            juce::String rep;
            const std::pair<const char*, model::SoundNature> kinds[] = { { "all", model::SoundNature::all }, { "synthetic", model::SoundNature::synthetic }, { "organic", model::SoundNature::organic } };
            for (auto [name, kind] : kinds)
            {
                b.setSoundNature (kind);
                for (juce::String q : { "", "piano" })
                {
                    b.setOpenCategories (every);
                    b.searchForTest (q);
                    int right = 0;
                    const auto ids = b.soundsForTest();
                    for (auto& id : ids)
                        right += model::fits (*cat.find (id), kind) ? 1 : 0;
                    rep << name << (q.isEmpty() ? "" : ", search \"" + q + "\"") << ": " << ids.size() << " sounds, " << right << " of the right kind\n";
                    if (q.isEmpty())
                        b.setOpenCategories ({ "Kicks", "Keys", "Strings & Brass" });
                    juce::FileOutputStream out (temp.getChildFile (juce::String ("beatbench-sounds-") + name + (q.isEmpty() ? "" : "-search") + ".png"));
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (shotOf (b), out);
                }
            }
            rep << "recordings in the program: " << engine::Instruments::shared().count() << "\n";
            temp.getChildFile ("beatbench-sounds-selftest.txt").replaceWithText (rep);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --picker-selftest: the sound picker: its lists, a search, a sound tried in the beat and put back, one chosen
    // (the channel's name follows, an own name stays), undo; how long each sound's preview takes to make; and the guide bringing
    // a covered window to the front. %TEMP%\\beatbench-picker-*.png, beatbench-picker-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--picker-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            juce::String rep;
            const auto check = [&rep] (const juce::String& what, bool ok) { rep << (ok ? "ok      " : "FAILED  ") << what << "\n"; };
            const auto shot = [&] (const juce::String& name)
            {
                juce::FileOutputStream out (temp.getChildFile ("beatbench-picker-" + name + ".png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
            };
            self->state.restore (model::projectToJson (model::demo()));
            auto& S = self->state.project();
            auto& p = self->soundPicker;
            const auto id = js::get (js::get (S, "channels")[0], "id").toString();
            const auto ch = [&] { return model::chan (self->state.project(), id); };
            const auto text = [&] { return juce::JSON::toString (ch()); };
            const auto name = [&] { return js::get (ch(), "name").toString(); };
            const auto before = text(), was = name(), type = js::get (ch(), "type").toString();
            const auto& cat = model::SoundCatalog::builtIn();
            self->rack.pickSound (id);
            check ("opens on the channel's own sound (" + p.selectedId() + ", " + juce::String (p.count()) + " in its category)", p.isOpen() && p.selectedId() == type);
            shot ("open");
            p.searchForTest ("warm pad");
            check ("a search finds sounds (" + juce::String (p.count()) + ")", p.count() > 0);
            p.selectForTest (0);
            shot ("search");
            p.searchForTest ({});
            p.beatForTest (true);
            p.selectForTest (3);
            const auto tried = js::get (ch(), "type").toString();
            check ("tried in the beat: " + type + " -> " + tried + ", playing " + (self->live.isPlaying() ? "yes" : "no"), tried != type && tried == p.selectedId() && self->live.isPlaying());
            shot ("beat");
            p.close();
            check ("cancelled: the channel is as it was", text() == before && ! p.isOpen());
            self->rack.pickSound (id);
            p.searchForTest ("snare");
            const auto* snare = cat.inCategory ("Snares").at (2);
            p.searchForTest (snare->name);
            const bool chosen = p.chooseForTest (snare->id);
            check ("chosen: " + was + " -> " + name(), chosen && name() == snare->name && js::get (ch(), "type").toString() == snare->id);
            self->undo (false);
            check ("one undo brings it back: " + name(), name() == was && js::get (ch(), "type").toString() == type);
            js::set (ch(), "name", "Kick 2");
            self->rack.setSound (id, snare->id);
            check ("a numbered name follows too: " + name(), name() == snare->name);
            auto c = ch();
            js::set (c, "name", "My thump");
            js::set (c, "ownName", true);
            self->rack.setSound (id, type);
            check ("a name you typed stays: " + name(), name() == "My thump");
            self->state.restore (model::projectToJson (self->state.project()));
            check ("and is still yours after saving and opening", js::truthy (js::get (model::chan (self->state.project(), id), "ownName")));
            if (self->live.isPlaying())
                self->togglePlay();
            // previews: made on the window's thread, so a slow one is a stutter
            double worst = 0, sum = 0;
            juce::String slowest;
            int n = 0, over = 0;
            for (auto& s : cat.all())
            {
                const auto t = juce::Time::getMillisecondCounterHiRes();
                self->previewSound (s.id);
                const double ms = juce::Time::getMillisecondCounterHiRes() - t;
                sum += ms;
                ++n;
                over += ms > 30 ? 1 : 0;
                if (ms > worst)
                {
                    worst = ms;
                    slowest = s.name;
                }
                if (sum > 30000)
                    break;
            }
            self->stopPreview();
            rep << "previews: " << n << " sounds, " << juce::String (sum / n, 1) << " ms each, longest " << juce::String (worst, 1) << " ms (" << slowest << "), " << over << " over 30 ms\n";
            // the guide: the Sidechain window open, but wholly behind the rack
            self->workspace.show ("sc");
            self->workspace.show ("rack");
            self->workspace.layout().toggleMax ("rack");
            const bool covered = self->workspace.layout().buried ("sc");
            self->tour.start ({ js::obj ({ { "target", "sc-trigger" }, { "text", "What ducks, and what makes it duck." } }) });
            check ("the guide brings a covered window to the front", covered && self->workspace.layout().front() == "sc" && ! self->workspace.layout().buried ("sc"));
            shot ("guide");
            self->tour.end();
            temp.getChildFile ("beatbench-picker-selftest.txt").replaceWithText (rep);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --battle-selftest: a battle from start to finish in the self-test's own folders: a kit as
    // beat-battle.net makes it (MP3s in a ZIP) and a few files that aren't part of it land in "Downloads"; the
    // kit comes in, goes on the rack, one sound is used, one kept, and the battle is finished, undone, finished.
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--battle-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        auto rep = std::make_shared<juce::String>();
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto shot = [self, temp] (const juce::String& name)
        {
            juce::FileOutputStream out (temp.getChildFile ("beatbench-battle-" + name + ".png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (shotOf (*self), out);
        };
        const auto state1 = [self, rep] (const juce::String& what)
        {
            *rep << what << ": battle " << (self->battle.isOn() ? "on" : "off") << ", " << self->battle.sounds().count ({}) << " sounds in "
                 << static_cast<int> (self->battle.sounds().allFolders().size()) << " kits, " << js::get (self->state.project(), "channels").size() << " channels, "
                 << sampler::SampleStore::shared().ids().size() << " samples stored, My sounds " << self->library.count ({}) << "\n";
        };
        juce::Timer::callAfterDelay (1200, [self, rep, temp, shot, state1]
        {
            if (self == nullptr)
                return;
            self->setSidePanels (true, true);
            self->battle.sounds().setOpen ({}, true);
            self->browser.refresh();
            state1 ("before");
            shot ("off");
            self->downloads.createDirectory();
            self->startBattle (false);
            state1 ("started");
            shot ("waiting");
            const auto work = self->downloads.getParentDirectory().getChildFile ("kit");
            work.createDirectory();
            const char* slots[] = { "synths_1", "synths_2", "synths_3", "percs_1", "percs_2", "vox", "fx_1", "fx_2", "openhats", "hihats", "kicks", "snares", "claps", "808s" };
            juce::ZipFile::Builder zip;
            int k = 0;
            for (auto* s : slots)
            {
                juce::AudioBuffer<float> b (2, 22050);
                const double f = 110 * std::pow (2.0, k++ / 7.0);
                for (int i = 0; i < b.getNumSamples(); ++i)
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, i, static_cast<float> (.4 * std::sin (juce::MathConstants<double>::twoPi * f * i / 44100) * std::exp (-i / 9000.0)));
                const auto mp3 = work.getChildFile (juce::String (s) + ".mp3");
                if (const auto r = io::writeMp3 (mp3, b, 44100, 192); r.failed())
                    *rep << "MP3 FAILED " << r.getErrorMessage() << "\n";
                zip.addFile (mp3, 0, "beat_battle_trap_kit/" + mp3.getFileName());
            }
            {
                juce::FileOutputStream os (self->downloads.getChildFile ("beat_battle_trap_kit.zip"));
                zip.writeToStream (os, nullptr);
            }
            work.getChildFile ("kicks.mp3").copyFileTo (self->downloads.getChildFile ("my own export.mp3"));
        });
        juce::Timer::callAfterDelay (7000, [self, rep, shot, state1]
        {
            if (self == nullptr)
                return;
            state1 ("kit downloaded");
            for (auto& it : self->battle.sounds().allItems())
                *rep << it.name << " " << juce::String (it.dur, 2) << " s; ";
            *rep << "\n";
            shot ("kit");
            juce::StringArray ids;
            for (auto& it : self->battle.sounds().allItems())
                ids.add (it.id);
            const auto one = ids[0];
            self->addBattleSounds (ids);
            state1 ("all added");
            self->undo (false);
            state1 ("undone at once");
            self->dropLibItems ({ one }, {}); // (dragged onto the rack)
            self->keepBattleSounds ({ ids[1] });
            state1 ("one used, one kept");
        });
        juce::Timer::callAfterDelay (9500, [self, rep, temp, shot, state1]
        {
            if (self == nullptr)
                return;
            self->finishBattle();
            state1 ("finished");
            shot ("finished");
            self->battle.undoFinish();
            state1 ("finish undone");
            self->finishBattle();
            state1 ("finished again");
            self->clearOldBattles();
            juce::Timer::callAfterDelay (1200, [self, rep, temp, state1]
            {
                if (self == nullptr)
                    return;
                state1 ("next start (2 samples should stay: the used and the kept one)");
                const auto sids = projectSids (self->state.project());
                int there = 0;
                for (auto& s : sids)
                    there += sampler::SampleStore::shared().has (s) ? 1 : 0;
                *rep << "the song's samples still here: " << there << " of " << sids.size() << "\n";
                temp.getChildFile ("beatbench-battle-selftest.txt").replaceWithText (*rep);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --freeplug-selftest: the free plug-ins window at a genre, a search and a small size, and one real
    // install into the self-test's own folder (unpacked, never loaded). %TEMP%\beatbench-freeplug-*.png, .txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--freeplug-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            const auto shot = [temp] (juce::Component* v, const juce::String& n)
            {
                const auto f = temp.getChildFile ("beatbench-freeplug-" + n + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (v->createComponentSnapshot (v->getLocalBounds()), out);
            };
            auto* v = ui::showFreePlugins (self.getComponent(), self->freePluginsHost(), "drill");
            shot (v, "drill");
            ui::showFreePlugins (self.getComponent(), self->freePluginsHost(), {}, "tape echo");
            shot (v, "search");
            v->setSize (760, 480);
            ui::showFreePlugins (self.getComponent(), self->freePluginsHost(), "start");
            shot (v, "small");
            v->setSize (1060, 700);
            ui::showFreePlugins (self.getComponent(), self->freePluginsHost(), {}, "filt-r");
            const auto* p = model::FreePlugins::builtIn().find ("filt-r");
            self->pluginInstaller->install (*p);
            auto tries = std::make_shared<int> (0);
            auto wait = std::make_shared<std::function<void()>>();
            *wait = [self, wait, tries, shot, temp, v = juce::Component::SafePointer<juce::Component> (v)]
            {
                if (self == nullptr)
                    return;
                if (self->pluginInstaller->state ("filt-r").isNotEmpty() && ++*tries < 120)
                {
                    juce::Timer::callAfterDelay (500, *wait);
                    return;
                }
                if (v != nullptr)
                    juce::Timer::callAfterDelay (700, [self, shot, temp, v]
                    {
                        if (v != nullptr)
                            shot (v, "installed");
                        juce::String rep;
                        rep << "installed: " << (self->pluginInstaller->installedHere ("filt-r") ? "yes" : "no") << " (" << self->pluginInstaller->versionHere ("filt-r") << ") " << self->pluginInstaller->failure ("filt-r") << "\n";
                        rep << "removed: " << (self->pluginInstaller->remove ("filt-r").wasOk() ? "yes" : "no") << ", still there: " << (self->pluginInstaller->installedHere ("filt-r") ? "yes" : "no") << "\n";
                        temp.getChildFile ("beatbench-freeplug-selftest.txt").replaceWithText (rep);
                        juce::JUCEApplicationBase::quit();
                    });
            };
            (*wait)();
        });
    }
    // Beatbench.exe --smooth-selftest: is the window ever stuck? The song plays while windows open, close and come to the front,
    // patterns change and steps are edited; another thread keeps asking the window for a sign of life.
    // Every wait over 50 ms is written down with what was going on: %TEMP%\\beatbench-smooth.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--smooth-selftest"))
    {
        struct Pulse final : juce::Thread
        {
            Pulse() : juce::Thread ("Pulse") {}
            ~Pulse() override { stopThread (6000); }
            void run() override
            {
                while (! threadShouldExit())
                {
                    auto back = std::make_shared<juce::WaitableEvent>();
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    juce::MessageManager::callAsync ([back] { back->signal(); });
                    while (! back->wait (5) && ! threadShouldExit()) {}
                    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                    waits.push_back (ms);
                    sleep (4);
                }
            }
            std::vector<double> waits;
        };
        auto pulse = std::make_shared<Pulse>();
        auto took = std::make_shared<std::map<juce::String, std::vector<double>>>();
        juce::Component::SafePointer<MainComponent> self (this);
        auto next = std::make_shared<std::function<void (int)>>();
        *next = [self, next, pulse, took] (int i)
        {
            if (self == nullptr)
                return;
            const auto timed = [&took] (const juce::String& what, const auto& f)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                f();
                (*took)[what].push_back (juce::Time::getMillisecondCounterHiRes() - t0);
            };
            if (i == 0)
            {
                // --project <file>: with that one, not the demo
                const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
                juce::String json;
                model::ProjectFile pf;
                if (const int at = args.indexOf ("--project"); at >= 0 && model::loadProjectText (juce::File (args[at + 1].unquoted()), json).wasOk() && model::readProjectText (json, pf).wasOk())
                    self->state.restore (model::projectToJson (pf.project));
                else
                    self->state.restore (model::projectToJson (model::demo()));
                self->togglePlay();
                pulse->startThread();
            }
            if (i >= 240)
            {
                pulse->stopThread (6000);
                auto w = pulse->waits;
                std::sort (w.begin(), w.end());
                juce::String r;
                r << static_cast<int> (w.size()) << " signs of life; usual wait " << juce::String (w[w.size() / 2], 1) << " ms, 99% under " << juce::String (w[w.size() * 99 / 100], 1) << " ms, longest " << juce::String (w.back(), 1)
                  << " ms, over 50 ms: " << static_cast<int> (std::count_if (w.begin(), w.end(), [] (double v) { return v > 50; })) << ", over 100 ms: " << static_cast<int> (std::count_if (w.begin(), w.end(), [] (double v) { return v > 100; }))
                  << "; gaps in the sound: " << self->live.underruns() << "\n"
                  << "  the sidechain's autopilot listened " << self->autopilotRuns << " times: " << self->sidechainView.autopilotText << "\n";
                for (auto& [what, ms] : *took)
                {
                    auto m = ms;
                    std::sort (m.begin(), m.end());
                    r << "  " << what << ": usually " << juce::String (m[m.size() / 2], 1) << " ms, longest " << juce::String (m.back(), 1) << " ms (" << static_cast<int> (m.size()) << " times)\n";
                }
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-smooth.txt").replaceWithText (r);
                juce::JUCEApplicationBase::quit();
                return;
            }
            static const char* const windows[] { "rack", "roll", "list", "mix", "smp", "voc", "sc", "graph" };
            const auto* w = windows[i % 8];
            if (i % 40 == 4) // (with time between them for what runs once the edits settle: the sidechain listens again)
                timed ("an edit", [&] { self->state.commit(); js::set (self->state.project(), "bpm", 120 + i % 9); self->state.changed(); });
            else if (i % 80 == 70)
                timed ("undo", [&] { self->undo (false); });
            else
                timed (juce::String (self->workspace.layout().win (w).open ? "close " : "open ") + w, [&] { self->workspace.toggle (w); });
            if (i % 6 == 5)
                timed ("autosave", [&] { model::projectToJson (self->state.project()); });
            if (i % 9 == 8)
                timed ("draw everything", [&] { self->repaint(); if (auto* p = self->getPeer()) p->performAnyPendingRepaintsNow(); });
            juce::Timer::callAfterDelay (60, [next, i] { (*next) (i + 1); });
        };
        juce::Timer::callAfterDelay (1500, [next] { (*next) (0); });
    }
    // Beatbench.exe --knobs-selftest [--project <file>]: turns the volume knobs while the song plays (the rack's, the mixer's and the
    // master), and writes down how loud it is before and after, and what each movement costs. %TEMP%\\beatbench-knobs.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--knobs-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-knobs.txt");
        file.replaceWithText ({});
        auto next = std::make_shared<std::function<void (int)>>();
        *next = [self, next, file] (int i)
        {
            if (self == nullptr)
                return;
            auto& st = self->state;
            const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
            if (i == 0)
            {
                juce::String json;
                model::ProjectFile pf;
                if (const int at = args.indexOf ("--project"); at >= 0 && model::loadProjectText (juce::File (args[at + 1].unquoted()), json).wasOk() && model::readProjectText (json, pf).wasOk())
                    st.restore (model::projectToJson (pf.project));
                else
                    st.restore (model::projectToJson (model::demo()));
                self->workspace.openOnlyForTest ({ "rack", "mix", "list" });
                self->togglePlay();
                if (js::get (st.project(), "mode").toString() == "song")
                    self->live.seek (640);
                juce::Timer::callAfterDelay (1500, [next] { (*next) (1); });
                return;
            }
            // turned from a to b in 20 steps, as a hand does it: the longest and usual time one takes
            const auto turn = [&st] (juce::Slider& k, double to)
            {
                std::vector<double> ms;
                const double from = k.getValue();
                for (int s = 1; s <= 20; ++s)
                {
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    k.setValue (from + (to - from) * s / 20, juce::sendNotificationSync);
                    ms.push_back (juce::Time::getMillisecondCounterHiRes() - t0);
                }
                st.endGesture();
                std::sort (ms.begin(), ms.end());
                return " each move " + juce::String (ms[10], 2) + " ms (longest " + juce::String (ms.back(), 2) + ")";
            };
            // pressed and dragged 60 pixels down, as a finger on the glass would (never the real mouse), and back up
            if (i == 1)
            {
                const auto first = js::get (js::get (st.project(), "channels")[0], "id").toString();
                for (const auto& [where, k] : { std::pair<const char*, juce::Slider*> { "rack", self->rack.volumeForTest (first) }, { "mixer", self->mixerView.faderForTest (first) }, { "mixer master", self->mixerView.faderForTest ("master") }, { "toolbar master", &self->toolbar.masterForTest() } })
                {
                    self->workspace.show (juce::String (where) == "rack" ? "rack" : "mix");
                    auto* peer = k->getPeer();
                    if (peer == nullptr)
                        continue;
                    const auto at = peer->getComponent().getLocalPoint (k, k->getLocalBounds().getCentre().toFloat());
                    const auto touch = [peer] (juce::Point<float> to, bool down)
                    {
                        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::touch, to, down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(), juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis());
                    };
                    const double before = k->getValue();
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    touch (at, true);
                    for (int s = 1; s <= 20; ++s)
                        touch (at.translated (0, s * 3.0f), true);
                    const double low = k->getValue();
                    touch (at.translated (0, 60), false);
                    const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / 20;
                    file.appendText ("dragged, " + juce::String (where).paddedRight (' ', 15) + juce::String (before, 3) + " -> " + juce::String (low, 3) + ", each move " + juce::String (ms, 2) + " ms" + (low < before ? "" : ": NOT MOVED (" + juce::String (peer->contains (at.toInt(), true) ? "FAILED" : "another window lies over it: run this alone") + ")") + "\n");
                    k->setValue (before, juce::sendNotificationSync);
                    st.endGesture();
                }
            }
            // the loudest channel here; and does a click on each knob reach it?
            static juce::String loudest;
            if (i == 1)
            {
                float top = -1;
                juce::String missed;
                int seen = 0;
                for (auto& c : *js::get (st.project(), "channels").getArray())
                {
                    const auto id = js::get (c, "id").toString();
                    const auto m = self->live.takeMeter (id);
                    if (std::max (m.first, m.second) > top)
                    {
                        top = std::max (m.first, m.second);
                        loudest = id;
                    }
                    for (const auto& [where, k] : { std::pair<const char*, juce::Slider*> { "rack", self->rack.volumeForTest (id) }, { "mixer", self->mixerView.faderForTest (id) } })
                    {
                        self->workspace.show (juce::String (where) == "rack" ? "rack" : "mix");
                        const auto at = k->getLocalBounds().getCentre();
                        auto* hit = self->getComponentAt (self->getLocalPoint (k, at));
                        ++seen;
                        if (hit != k && ! k->isParentOf (hit))
                            missed << "  " << where << " " << js::get (c, "name").toString() << " at " << self->getLocalPoint (k, at).toString() << (k->isShowing() ? "" : " (not showing)") << ": " << (hit == nullptr ? "nothing" : typeid (*hit).name()) << " \"" << (hit == nullptr ? juce::String() : hit->getName()) << "\"\n";
                    }
                }
                file.appendText (juce::String (seen) + " knobs, a click misses:\n" + missed + "loudest here: " + js::get (model::chan (st.project(), loudest), "name").toString() + "\n");
            }
            const auto busiest = loudest;
            static const char* const what[] { "", "as it is", "its channel down in the rack", "and up again", "down in the mixer", "and up again", "the master down", "and up again" };
            juce::String did;
            juce::Slider* rk = self->rack.volumeForTest (busiest);
            juce::Slider* mx = self->mixerView.faderForTest (busiest);
            static double was = 0, wasMaster = 0;
            if (i == 1) { was = rk->getValue(); wasMaster = self->mixerView.faderForTest ("master")->getValue(); }
            if (i == 2) did = turn (*rk, 0);
            if (i == 3) did = turn (*rk, was);
            if (i == 4) did = turn (*mx, 0);
            if (i == 5) did = turn (*mx, was);
            if (i == 6) did = turn (self->toolbar.masterForTest(), .1);
            if (i == 7) did = turn (self->toolbar.masterForTest(), wasMaster);
            const int gaps = self->live.underruns();
            self->live.takeLoad();
            juce::Timer::callAfterDelay (400, [self, next, i, file, did, busiest, gaps]
            {
                if (self == nullptr)
                    return;
                self->live.takeMeter ("master"), self->live.takeMeter (busiest);
                juce::Timer::callAfterDelay (1600, [self, next, i, file, did, busiest, gaps]
                {
                    if (self == nullptr)
                        return;
                    const auto m = self->live.takeMeter ("master"), c = self->live.takeMeter (busiest);
                    const auto load = self->live.takeLoad();
                    const auto db = [] (std::pair<float, float> p) { return juce::String (juce::Decibels::gainToDecibels (std::max (p.first, p.second), -90.0f), 1).paddedLeft (' ', 6) + " dB"; };
                    file.appendText (juce::String (what[i]).paddedRight (' ', 30) + "channel " + db (c) + ", all " + db (m) + ", load " + juce::String (juce::roundToInt (load.first * 100)) + "% (peak " + juce::String (juce::roundToInt (load.second * 100)) + "%), gaps "
                                     + juce::String (self->live.underruns() - gaps) + "," + did + "\n");
                    if (i < 7)
                        return (*next) (i + 1);
                    // what one change costs, part by part
                    const auto time = [&] (const char* name, const std::function<void()>& f)
                    {
                        const double t0 = juce::Time::getMillisecondCounterHiRes();
                        for (int k = 0; k < 5; ++k)
                            f();
                        file.appendText ("  " + juce::String (name).paddedRight (' ', 22) + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 5, 2) + " ms\n");
                    };
                    auto& S = self->state.project();
                    time ("undo snapshot", [&] { self->state.commit(); });
                    time ("everything", [&] { self->state.changed(); });
                    time ("plug-ins", [&] { self->syncPlugins(); });
                    time ("instruments", [&] { engine::Instruments::shared().prepare (S); });
                    time ("stretches", [&] { sampler::prepareStretches (S, false); });
                    time ("live MIDI", [&] { self->liveMidi.setProject (S); });
                    time ("vocals", [&] { vocals::VocalProcessor::shared().update (S); });
                    time ("browser", [&] { self->browser.setProject (S); });
                    time ("live player", [&] { self->live.setProject (S); });
                    time ("live player, a knob", [&] { self->live.setProject (S, true); });
                    time ("a knob, everything", [&] { self->state.soundChanged(); });
                    time ("rack", [&] { self->rack.refresh(); });
                    time ("roll", [&] { self->roll.refresh(); });
                    time ("playlist", [&] { self->playlistWindow.refresh(); });
                    time ("mixer", [&] { self->mixerView.refresh(); });
                    time ("sidechain", [&] { self->sidechainView.refresh(); });
                    time ("vocal", [&] { self->vocalView.refresh(); });
                    time ("sampler", [&] { self->samplerView.refresh(); });
                    time ("graph", [&] { self->graphView.refresh(); });
                    time ("autosave text", [&] { model::projectToJson (S); });
                    juce::JUCEApplicationBase::quit();
                });
            });
        };
        juce::Timer::callAfterDelay (1500, [next] { (*next) (0); });
    }
    // Beatbench.exe --frames-selftest [--project <file>]: what drawing costs. The window fills the screen; for a few seconds each:
    // nothing moving, playing with one window at a time, playing with all of them, a window dragged about. For each: frames a second,
    // how long one takes to draw, and how busy that keeps the window's thread. %TEMP%\beatbench-frames.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--frames-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        struct Scene { juce::String name; juce::StringArray windows; bool play, drag; juce::String by {}; };
        auto scenes = std::make_shared<std::vector<Scene>> (std::vector<Scene> {
            { "nothing moving", { "list", "rack", "roll", "sc", "mix" }, false, false },
            { "playing: no windows", {}, true, false },
            { "playing: rack", { "rack" }, true, false },
            { "playing: roll", { "roll" }, true, false },
            { "playing: list", { "list" }, true, false },
            { "playing: mix", { "mix" }, true, false },
            { "playing: sc", { "sc" }, true, false },
            { "playing: all", { "list", "rack", "roll", "sc", "mix" }, true, false },
            { "playing: all, one dragged", { "list", "rack", "roll", "sc", "mix" }, true, true } });
        // each window dragged by its title bar over all the others, as a mouse does it (500 events a second)
        const juce::StringArray every { "list", "rack", "roll", "sc", "mix", "graph", "smp", "voc" };
        for (const bool play : { false, true })
            for (auto& id : every)
                scenes->push_back ({ juce::String (play ? "playing" : "stopped") + ", drag " + id, every, play, true, id });
        if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--drags"))
            scenes->erase (scenes->begin() + 1, scenes->begin() + 9);
        auto next = std::make_shared<std::function<void (size_t)>>();
        *next = [self, next, scenes] (size_t i)
        {
            if (self == nullptr)
                return;
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-frames.txt");
            if (i == 0)
            {
                const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
                juce::String json;
                model::ProjectFile pf;
                if (const int at = args.indexOf ("--project"); at >= 0 && model::loadProjectText (juce::File (args[at + 1].unquoted()), json).wasOk() && model::readProjectText (json, pf).wasOk())
                    self->state.restore (model::projectToJson (pf.project));
                else
                    self->state.restore (model::projectToJson (model::demo()));
                if (auto* top = self->getTopLevelComponent())
                    top->setBounds (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.toNearestInt());
                file.replaceWithText ("window " + self->getLocalBounds().toString() + "\n");
            }
            if (i >= scenes->size())
            {
                // and what an edit costs, all of it at once on the window's thread
                const auto time = [&] (const juce::String& what, int times, const std::function<void (int)>& f)
                {
                    double worst = 0, sum = 0;
                    for (int k = 0; k < times; ++k)
                    {
                        const double t = juce::Time::getMillisecondCounterHiRes();
                        f (k);
                        const double ms = juce::Time::getMillisecondCounterHiRes() - t;
                        sum += ms;
                        worst = std::max (worst, ms);
                    }
                    file.appendText (what.paddedRight (' ', 28) + juce::String (sum / times, 2) + " ms (longest " + juce::String (worst, 2) + ")\n");
                };
                auto& st = self->state;
                const auto ch0 = [&st] { return js::get (st.project(), "channels")[0]; };
                time ("an undo snapshot", 20, [&] (int k) { juce::ignoreUnused (k); st.commit(); });
                time ("telling every view", 20, [&] (int k) { js::set (ch0(), "vol", .5 + .01 * k); st.changed(); });
                time ("picking a channel", 20, [&] (int k) { const auto c = js::get (st.project(), "channels"); js::set (st.project(), "sel", js::get (c[k % c.size()], "id")); st.changed(); });
                time ("picking a pattern", 20, [&] (int k) { const auto c = js::get (st.project(), "patterns"); js::set (st.project(), "cur", js::get (c[k % c.size()], "id")); st.changed(); });
                time ("a window opened, closed", 20, [&] (int k) { k % 2 == 0 ? self->workspace.show ("mix") : self->workspace.toggle ("mix"); });
                time ("opening the sound picker", 6, [&] (int) { self->rack.pickSound (js::get (ch0(), "id").toString()); self->soundPicker.close(); });
                juce::JUCEApplicationBase::quit();
                return;
            }
            const auto& s = (*scenes)[i];
            self->workspace.openOnlyForTest (s.windows);
            if (i == 0 && juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--plugin-windows")) // the project's effects, their windows open
                for (auto& [uid, slot] : self->fxSlots)
                {
                    self->showEffectWindow (uid);
                    file.appendText ("open: " + slot->instance().getName() + "\n");
                }
            if (self->live.isPlaying() != s.play)
                self->togglePlay();
            // (a moment to settle, then the measuring)
            juce::Timer::callAfterDelay (i == 0 ? 2500 : 500, [self, next, scenes, i, file]
            {
                if (self == nullptr)
                    return;
                ui::FrameStats::parts.clear();
                ui::FrameStats::on = true;
                const double t0 = juce::Time::getMillisecondCounterHiRes(), c0 = platform::threadCpuMs();
                const auto by = (*scenes)[i].by;
                auto events = std::make_shared<std::thread>();
                ui::FrameStats::waits.clear();
                if (by.isNotEmpty())
                {
                    auto& w = self->workspace;
                    w.show (by);
                    w.dragStepForTest (by, 0, {});
                    // --mouse-hz <n>: how often it reports (1000; gaming mice up to 8000). As Windows does it, one waits at most.
                    const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
                    const int at = args.indexOf ("--mouse-hz");
                    const double every = 1000.0 / (at >= 0 ? std::max (60, args[at + 1].getIntValue()) : 1000);
                    *events = std::thread ([self, by, every]
                    {
                        auto waiting = std::make_shared<std::atomic<bool>> (false);
                        const double begun = juce::Time::getMillisecondCounterHiRes();
                        for (double next = begun, now = begun; now < begun + 2000; now = juce::Time::getMillisecondCounterHiRes())
                        {
                            if (now < next)
                            {
                                std::this_thread::yield();
                                continue;
                            }
                            next = std::max (next + every, now - 4);
                            if (waiting->exchange (true))
                                continue;
                            const double s = (now - begun) / 1000;
                            juce::MessageManager::callAsync ([self, by, waiting, s, now]
                            {
                                *waiting = false;
                                ui::FrameStats::asked (now);
                                if (self != nullptr)
                                    self->workspace.dragStepForTest (by, 1, { juce::roundToInt (160 * std::sin (s * 10)), juce::roundToInt (90 * std::sin (s * 15)) });
                            });
                        }
                    });
                }
                else if ((*scenes)[i].drag)
                    for (int k = 0; k < 200; ++k)
                        juce::Timer::callAfterDelay (10 * k, [self, k]
                        {
                            if (self != nullptr)
                                self->workspace.window ("rack").setTopLeftPosition (200 + 3 * (k < 100 ? k : 200 - k), 120 + (k < 100 ? k : 200 - k));
                        });
                juce::Timer::callAfterDelay (2200, [self, next, scenes, i, t0, c0, file, by, events]
                {
                    if (events->joinable())
                        events->join();
                    if (self == nullptr)
                        return;
                    ui::FrameStats::on = false;
                    const double wall = juce::Time::getMillisecondCounterHiRes() - t0;
                    const auto& f = ui::FrameStats::parts["frame"];
                    juce::String r ((*scenes)[i].name.paddedRight (' ', 28));
                    r << juce::String (juce::roundToInt (f.count * 1000 / wall)).paddedLeft (' ', 4) << " frames/s, each " << juce::String (f.count > 0 ? f.ms / f.count : 0, 2) << " ms (longest " << juce::String (f.longest, 1)
                      << "), window thread busy " << juce::String ((platform::threadCpuMs() - c0) / wall * 100, 1) << "%";
                    for (auto& [n, p] : ui::FrameStats::parts)
                        if (n != "frame" && p.count > 0)
                            r << " | " << n << " " << juce::String (p.ms / p.count, 2) << " x" << p.count;
                    if (auto late = ui::FrameStats::waits; ! late.empty())
                    {
                        std::sort (late.begin(), late.end());
                        r << " | behind the mouse: usually " << juce::String (late[late.size() / 2], 1) << " ms, 99% under " << juce::String (late[late.size() * 99 / 100], 1) << ", longest " << juce::String (late.back(), 1);
                    }
                    r << " | last drawn " << ui::FrameStats::area.toString();
                    file.appendText (r + "\n");
                    if (by.isNotEmpty())
                        self->workspace.dragStepForTest (by, -1, {});
                    (*next) (i + 1);
                });
            });
        };
        juce::Timer::callAfterDelay (1500, [next] { (*next) (0); });
    }
    // Beatbench.exe --new-selftest: a new empty project from every kind of moment: each window open, stopped and playing,
    // the song finished or not, a sampler, a vocal track; undone and done again. %TEMP%\beatbench-new-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--new-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        const auto report = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-new-selftest.txt");
        report.replaceWithText ({});
        auto next = std::make_shared<std::function<void (int)>>();
        *next = [self, next, report] (int i)
        {
            if (self == nullptr)
                return;
            static const char* const windows[] { "rack", "roll", "list", "mix", "smp", "voc", "sc", "graph" };
            if (i >= 48)
            {
                report.appendText ("done\n");
                juce::JUCEApplicationBase::quit();
                return;
            }
            const auto* w = windows[i % 8];
            const bool play = (i / 8) % 2 == 1, finished = i / 16 == 1, clear = i >= 32; // (the last rounds: Clear all in the rack instead)
            report.appendText (juce::String (i) + ": " + w + (play ? ", playing" : "") + (finished ? ", finished" : "") + (clear ? ", clear all" : "") + "... "); // (written first: the last line tells where it ended)
            auto S = model::demo();
            if (finished)
                js::set (S, "finish", js::obj ({ { "on", true }, { "eq", juce::Array<juce::var> { 1.0, 0.0, 0.0, -1.0 } }, { "gain", 6.0 }, { "ceil", -1.0 } }));
            self->state.restore (model::projectToJson (S));
            juce::Array<juce::var> more { js::obj ({ { "do", "sampler" }, { "sample", "Kicks: Kick" }, { "name", "Mine" } }), js::obj ({ { "do", "vocalTrack" }, { "name", "Voice" } }) };
            self->state.commit();
            assistant::run (self->state, more, self->assistant.hooks);
            self->state.changed();
            if (! self->workspace.layout().win (w).open)
                self->workspace.toggle (w);
            if (play)
                self->live.play();
            juce::Timer::callAfterDelay (350, [self, next, report, i, play, clear]
            {
                if (self == nullptr)
                    return;
                const auto before = js::get (self->state.project(), "channels").size();
                if (clear)
                    self->rack.clearAll();
                else
                    self->newProject();
                if (play)
                    self->live.play();
                juce::Timer::callAfterDelay (150, [self, next, report, i, clear, before]
                {
                    if (self == nullptr)
                        return;
                    if (i == 28)
                        if (juce::PNGImageFormat png; true)
                        {
                            auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-new-cleared.png");
                            f.deleteFile();
                            if (auto o = f.createOutputStream())
                                png.writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), *o);
                        }
                    const auto gone = js::get (self->state.project(), "channels").size();
                    self->undo (false);
                    const auto back = js::get (self->state.project(), "channels").size();
                    if (clear)
                        report.appendText (juce::String (before) + " > " + juce::String (gone) + " > " + juce::String (back) + " ");
                    if (i == 28)
                        if (juce::PNGImageFormat png; true)
                        {
                            auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-new-back.png"); // (the rack with its Clear all button)
                            f.deleteFile();
                            if (auto o = f.createOutputStream())
                                png.writeImageToStream (self->rack.createComponentSnapshot (self->rack.getLocalBounds()), *o);
                        }
                    self->undo (true);
                    juce::Timer::callAfterDelay (150, [self, next, report, i]
                    {
                        if (self == nullptr)
                            return;
                        self->live.stop();
                        report.appendText ("fine\n");
                        (*next) (i + 1);
                    });
                });
            });
        };
        juce::Timer::callAfterDelay (1500, [next] { (*next) (0); });
    }
    // Beatbench.exe --finish-selftest: a beat balanced and mastered in the Finish the song window, before, during and
    // after, and the mixer's Master. %TEMP%\beatbench-finish-*.png, .txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--finish-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            const auto shot = [temp] (juce::Component* v, const juce::String& n)
            {
                const auto f = temp.getChildFile ("beatbench-finish-" + n + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (v->createComponentSnapshot (v->getLocalBounds()), out);
            };
            self->finishSong();
            juce::Component::SafePointer<juce::Component> v (ui::showFinish (self.getComponent(), { &self->state, {}, {}, {}, {} }));
            shot (v, "open");
            const auto was = self->state.snap();
            self->finishSong ({ true });
            juce::Timer::callAfterDelay (400, [v, shot] { if (v != nullptr) shot (v, "working"); });
            auto tries = std::make_shared<int> (0);
            auto wait = std::make_shared<std::function<void()>>();
            *wait = [self, wait, tries, shot, temp, v, was]
            {
                if (self == nullptr || v == nullptr)
                    return;
                if (ui::finishBusy() && ++*tries < 400)
                {
                    juce::Timer::callAfterDelay (250, *wait);
                    return;
                }
                shot (v, "done");
                juce::String rep;
                const auto f = js::get (self->state.project(), "finish");
                rep << "took about " << juce::String (*tries * .25, 1) << " s\nfinish: " << juce::JSON::toString (f, true) << "\nchanged: " << (self->state.snap() != was ? "yes" : "no") << "\n";
                self->mixerView.select ("master");
                if (! self->workspace.layout().win ("mix").open)
                    self->workspace.toggle ("mix");
                shot (&self->mixerView, "mixer");
                self->undo (false);
                rep << "undone: " << (self->state.snap() == was ? "yes" : "no") << "\n";
                temp.getChildFile ("beatbench-finish-selftest.txt").replaceWithText (rep);
                juce::JUCEApplicationBase::quit();
            };
            (*wait)();
        });
    }
    // Beatbench.exe --aivocal-selftest --voices <folder>: the AI vocals window without the voices, then words made into
    // sounds by hand and by the assistant. %TEMP%\beatbench-aivocal-*.png, .txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--aivocal-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
            const juce::File folder (args[args.indexOf ("--voices") + 1].unquoted());
            struct Run
            {
                juce::SharedResourcePointer<voice::VoicesHome> home;
                juce::Component::SafePointer<juce::Component> v;
                juce::String rep;
                int step = 0, tries = 0;
            };
            auto run = std::make_shared<Run>();
            const auto shot = [temp] (juce::Component* c, const juce::String& n)
            {
                const auto f = temp.getChildFile ("beatbench-aivocal-" + n + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (c->createComponentSnapshot (c->getLocalBounds()), out);
            };
            run->home->voices.useFolder (temp.getChildFile ("beatbench-selftest-data/no-voices"));
            self->aiVocal();
            run->v = ui::showAiVocal (self.getComponent(), {}, { "Lose control" });
            shot (run->v, "first");
            run->rep << "without the voices: installed " << (run->home->voices.installed() ? "yes" : "no") << "\n";
            run->home->voices.useFolder (folder);
            run->rep << "with them: installed " << (run->home->voices.installed() ? "yes" : "no") << "\n";
            auto next = std::make_shared<std::function<void()>>();
            *next = [self, run, shot, temp, next]
            {
                if (self == nullptr)
                    return;
                if ((run->home->busy() || ui::aiVocalBusy()) && ++run->tries < 300)
                {
                    juce::Timer::callAfterDelay (100, *next);
                    return;
                }
                const auto tell = [&] (const juce::String& what)
                {
                    run->rep << what << " (after about " << juce::String (run->tries * .1, 1) << " s)\n  My sounds:";
                    for (auto& i : self->library.allItems())
                        run->rep << " [" << self->library.path (i.folder) << "/" << i.name << ", " << juce::String (i.dur, 2) << " s, " << i.chs << " ch, root " << i.root << "]";
                    run->rep << "\n  rack:";
                    for (auto& c : *js::get (self->state.project(), "channels").getArray())
                        if (js::get (c, "type").toString() == "sampler")
                            run->rep << " [" << js::get (c, "name").toString() << ", root " << js::get (js::get (c, "smp"), "root").toString() << "]";
                    run->rep << "\n  playing: " << (self->engine.isClipPlaying (self->previewClip) ? "yes" : "no") << "\n";
                };
                const auto say = [&] (const juce::String& words)
                {
                    juce::Random rnd (1);
                    const auto r = assistant::local (words, self->state.project(), rnd);
                    run->rep << "\"" << words << "\" -> " << r.say << "\n  " << juce::JSON::toString (juce::var (r.actions), true) << "\n";
                    assistant::run (self->state, r.actions, self->assistant.hooks);
                };
                run->tries = 0;
                switch (run->step++)
                {
                    case 0:
                    case 1:
                    case 2:
                    case 3:
                    case 4:
                    case 5:
                    case 6:
                    {
                        // previews: a voice, a style, an effect, five voices clicked at once, back to the first, then the sliders
                        static double began = 0;
                        const auto now = juce::Time::getMillisecondCounterHiRes();
                        const int n = run->step - 1;
                        if (n > 0)
                            run->rep << "preview " << n << ": within " << juce::String (now - began, 0) << " ms, playing " << (self->engine.isClipPlaying (self->previewClip) ? "yes" : "no")
                                     << ", My sounds " << static_cast<int> (self->library.allItems().size()) << "\n";
                        if (n == 3 || n == 5)
                            shot (run->v, n == 3 ? "preview" : "song");
                        if (n == 0)
                            self->aiVocal(); // (with the app behind it again)
                        began = now;
                        if (n == 0) ui::aiVocalPick (0, -1, -1);
                        if (n == 1) ui::aiVocalPick (-1, 1, -1);
                        if (n == 2) ui::aiVocalPick (-1, -1, 2);
                        if (n == 3) for (int i : { 3, 4, 9, 12, 14 }) ui::aiVocalPick (i, -1, -1);
                        if (n == 4) ui::aiVocalPick (0, static_cast<int> (voice::Way::song), 0);
                        if (n == 5) ui::aiVocalSlide (2, 7);
                        if (n == 6) { self->stopPreview(); ui::aiVocalSlide (1, 0); self->aiVocal ({ "Lose control", 2, 0, 0, true, false }); }
                        break;
                    }
                    case 7: tell ("typed"); shot (run->v, "made"); say ("add a girl singing \"take me higher\" to the beat"); break;
                    case 8: break; // (the assistant's comes in a moment)
                    case 9: tell ("the assistant"); say ("make a robot voice that says Kaytranada in the club"); break;
                    case 10: self->aiVocal ({ juce::String (juce::CharPointer_UTF8 ("君が大好き, Привет København")), 2, static_cast<int> (voice::Way::song), 0, true, false }); break;
                    case 11:
                        tell ("the assistant again, and other alphabets");
                        shot (run->v, "three");
                        shot (&self->browser, "browser");
                        if (! self->workspace.layout().win ("voc").open)
                            self->workspace.toggle ("voc");
                        shot (&self->vocalView, "studio");
                        self->aiVocal ({ "Closed while it works", 3, 0, 0, true, false });
                        if (juce::Component* c = run->v)
                            if (auto* w = dynamic_cast<juce::DialogWindow*> (c->getTopLevelComponent()))
                                w->closeButtonPressed();
                        break;
                    default:
                        tell ("window closed meanwhile (" + juce::String (run->v == nullptr ? "gone" : "still there") + ")");
                        temp.getChildFile ("beatbench-aivocal-selftest.txt").replaceWithText (run->rep);
                        juce::JUCEApplicationBase::quit();
                        return;
                }
                juce::Timer::callAfterDelay (300, *next);
            };
            juce::Timer::callAfterDelay (300, *next);
        });
    }
    // Beatbench.exe --graph-selftest: the Graph window: an example, a broken and a changed equation while it plays, building up,
    // then into the beat as sounds and as notes. %TEMP%\beatbench-graph-*.png, .txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--graph-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        auto step = std::make_shared<int> (0);
        auto rep = std::make_shared<juce::String>();
        auto next = std::make_shared<std::function<void()>>();
        *next = [self, step, rep, next]
        {
            if (self == nullptr)
                return;
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            auto& v = self->graphView;
            const auto shot = [&] (juce::Component& c, const juce::String& n)
            {
                const auto f = temp.getChildFile ("beatbench-graph-" + n + ".png");
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), out);
            };
            const auto say = [&] (const juce::String& what)
            {
                *rep << what << ": playing " << (self->engine.isClipPlaying (self->graphClip) ? "yes" : "no") << ", at " << static_cast<juce::int64> (self->engine.clipPlayed()) << ", curves drawn in " << juce::String (v.drawMs(), 1)
                     << " ms, channels " << js::get (self->state.project(), "channels").size() << ", patterns " << js::get (self->state.project(), "patterns").size() << "\n";
            };
            int wait = 500;
            switch ((*step)++)
            {
                case 0: self->workspace.show ("graph"); break;
                case 1: shot (v, "first"); v.open ("Hardtekk"); v.play(); break;
                case 2: say ("the example"); shot (v, "playing"); v.typeForTest (0, "12 + 7sin(pi floor(2x)/3"); break;
                case 3: say ("half an equation"); shot (v, "broken"); v.typeForTest (0, "12 + a sin(pi x) {{2x} < .8}"); break;
                case 4: say ("another one, with a slider"); shot (v, "slider"); v.play (-1, true); wait = 4200; break;
                case 5: say ("building up"); shot (v, "build"); v.play (1); break;
                case 6: say ("one line"); self->live.play(); wait = 1200; break;
                case 7:
                {
                    const double song = self->live.currentStep() / 4, own = static_cast<double> (self->engine.clipPlayed()) / self->engine.getSampleRate() * static_cast<double> (js::get (self->state.project(), "bpm")) / 60;
                    say ("with the song (apart by " + juce::String (std::remainder (own - song, 4.0), 3) + " beats)");
                    self->live.stop();
                    v.stop();
                    v.open ("House");
                    juce::Random rnd (1);
                    const auto r = assistant::local ("make a phonk beat using only math", self->state.project(), rnd);
                    *rep << r.say << "\n";
                    assistant::run (self->state, r.actions, self->assistant.hooks);
                    break;
                }
                case 8:
                    say ("asked for");
                    shot (v, "phonk");
                    if (auto* b = dynamic_cast<juce::Button*> (v.findChildWithID ("useAll")))
                        b->onClick();
                    break;
                case 9:
                {
                    say ("in the piano roll");
                    shot (*self, "roll");
                    self->workspace.show ("rack");
                    shot (*self, "rack");
                    // the pattern sounds like the graph
                    *rep << "saved in the project: " << js::get (js::get (self->state.project(), "graph"), "title").toString() << "\n";
                    self->undo (false);
                    say ("undone");
                    v.soundForTest (0);
                    break;
                }
                case 10: say ("one line as a loop"); shot (*self, "loop"); v.setSize (840, 480); shot (v, "small"); break;
                case 11: self->workspace.show ("graph"); v.open ("Hardtekk"); v.typeForTest (6, "24 + 9mod(x, 2)"); break;
                case 12: say ("drawn but silent"); v.select (6); shot (v, "silent"); v.fixForTest (6); break;
                case 13:
                case 14:
                case 15:
                {
                    const int n = *step - 14;
                    if (n == 0)
                    {
                        shot (v, "heard");
                        *rep << "how loud after the fix: " << v.sheet().lines[6].loud << "\n";
                    }
                    juce::Random rnd (2);
                    static const char* const asks[] { "make a synthwave beat", "another one", "turn it into drill" };
                    if (const auto* words = asks[n]; words != nullptr)
                    {
                        const auto u = self->assistant.uiInfo();
                        assistant::lookingAt (u.frontWindow == "graph", u.graph);
                        const auto r = assistant::local (words, self->state.project(), rnd);
                        *rep << "> " << words << " (in front: " << u.frontWindow << ")\n" << r.say << "\n";
                        assistant::run (self->state, r.actions, self->assistant.hooks);
                    }
                    break;
                }
                case 16:
                    say ("changed by asking");
                    shot (v, "asked");
                    *rep << "title: " << v.sheet().title << "\n";
                    if (auto* b = dynamic_cast<juce::Button*> (v.findChildWithID ("useAll")))
                        b->onClick();
                    break;
                case 17:
                    shot (*self, "askedroll");
                    if (auto* b = dynamic_cast<juce::Button*> (v.findChildWithID ("clearGraph")))
                        b->onClick();
                    break;
                case 18:
                    *rep << "cleared: " << v.sheet().lines.size() << " lines, title \"" << v.sheet().title << "\"\n";
                    shot (v, "cleared");
                    self->undo (false);
                    break;
                case 19: *rep << "undone: " << v.sheet().lines.size() << " lines, title \"" << v.sheet().title << "\"\n"; break;
                default:
                    temp.getChildFile ("beatbench-graph-selftest.txt").replaceWithText (*rep);
                    juce::JUCEApplicationBase::quit();
                    return;
            }
            juce::Timer::callAfterDelay (wait, *next);
        };
        juce::Timer::callAfterDelay (1500, *next);
    }
    // Beatbench.exe --about-selftest: the About and Licences windows, pictured to %TEMP%\beatbench-about-*.png
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--about-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            ui::showAbout (self.getComponent());
            ui::showLicences (self.getComponent());
            ui::showReport (self.getComponent(), self->reportText(), [] {});
            juce::Timer::callAfterDelay (700, []
            {
                int n = 0;
                for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                    if (auto* w = dynamic_cast<juce::DialogWindow*> (juce::Desktop::getInstance().getComponent (i)))
                    {
                        juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-about-" + juce::String (++n) + ".png"));
                        out.setPosition (0);
                        out.truncate();
                        juce::PNGImageFormat().writeImageToStream (w->createComponentSnapshot (w->getLocalBounds()), out);
                    }
                juce::JUCEApplicationBase::quit();
            });
        });
    }
    // Beatbench.exe --learn-selftest: MIDI learn through the MIDI input's own handler (made-up messages from a
    // "Selftest" device): learn a CC for the first channel's volume, soft takeover, a note for its on/off
    // light, a note for Play; the settings' mappings are put back afterwards. Report: beatbench-learn-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--learn-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            const auto saved = js::deepCopy (self->settings.get ("midiMaps"));
            auto& S = self->state.project();
            auto ch1 = js::get (S, "channels")[0];
            juce::String r;
            const auto send = [self] (const juce::MidiMessage& m)
            {
                self->liveMidi.handle ("selftest", "Selftest", m, juce::Time::getMillisecondCounterHiRes());
                self->drainMidi();
            };
            js::set (ch1, "vol", .8);
            self->state.changed();
            self->learnTarget = "ch1.vol";
            self->liveMidi.setLearning (true);
            send (juce::MidiMessage::controllerEvent (1, 21, 30));
            r << "learned: " << (self->midiMaps.empty() ? juce::String ("nothing") : midi::sourceText (self->midiMaps.back()) + " -> " + self->midiMaps.back().target) << "\n";
            send (juce::MidiMessage::controllerEvent (1, 21, 40));
            r << "knob low, volume stays: " << js::toNumber (ch1, "vol") << "\n";
            send (juce::MidiMessage::controllerEvent (1, 21, 110));
            r << "knob past it, caught: " << juce::String (js::toNumber (ch1, "vol"), 3) << " (" << juce::String (110 / 127.0, 3) << ")\n";
            send (juce::MidiMessage::controllerEvent (1, 21, 64));
            r << "follows: " << juce::String (js::toNumber (ch1, "vol"), 3) << "\n";
            self->learnTarget = "ch1.mute";
            self->liveMidi.setLearning (true);
            send (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100));
            send (juce::MidiMessage::noteOff (1, 40));
            const bool m0 = js::truthy (js::get (ch1, "mute"));
            send (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100));
            send (juce::MidiMessage::noteOff (1, 40));
            r << "pad toggles on/off: " << (m0 ? "on" : "off") << " -> " << (js::truthy (js::get (ch1, "mute")) ? "muted" : "on") << "\n";
            self->learnTarget = "play";
            self->liveMidi.setLearning (true);
            send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100));
            send (juce::MidiMessage::noteOff (1, 36));
            send (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100));
            r << "pad starts playback: " << (self->live.isPlaying() ? "yes" : "no") << ", mappings " << static_cast<int> (self->midiMaps.size()) << "\n";
            if (self->live.isPlaying())
                self->togglePlay();
            self->settings.set ("midiMaps", saved);
            self->loadMidiMaps();
            juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-learn-selftest.txt").replaceWithText (r);
            juce::JUCEApplicationBase::quit();
        });
    }
    // Beatbench.exe --lesson-selftest: the tutorial from the genre picker through every step of a trap beat, each
    // part done by its example; the report goes to %TEMP%\\beatbench-lesson-selftest.txt, pictures to beatbench-lesson-*.png
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--lesson-selftest"))
    {
        settings.detach();
        juce::Component::SafePointer<MainComponent> self (this);
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto shot = [self, dir] (const juce::String& name)
        {
            juce::FileOutputStream out (dir.getChildFile ("beatbench-lesson-" + name + ".png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
        };
        auto r = std::make_shared<juce::String>();
        auto next = std::make_shared<std::function<void (int)>>();
        *next = [self, next, r, shot, dir] (int tries)
        {
            if (self == nullptr)
                return;
            auto& L = self->lessonPanel;
            L.tick();
            const int step = L.stepIndex(), part = L.partIndex();
            if (const auto at = L.pointsAt(); part >= 0 && tries < 160 && (at.startsWith ("btn-") || at == "auto-sc"))
            {
                // a closed or covered window: its ringed button, as the card says
                const bool points = ! L.ring().isEmpty();
                *r << "step " << step + 1 << " part " << part + 1 << ": press " << at << (points ? "" : "  NOTHING THERE") << "\n";
                self->windowButton (at == "auto-sc" ? juce::String ("sc") : at.fromFirstOccurrenceOf ("-", false, false), false);
                juce::Timer::callAfterDelay (120, [next, tries] { (*next) (tries + 1); });
                return;
            }
            if (auto* w = self->roll.findParentComponentOfClass<ui::FloatingWindow>(); w != nullptr && L.pointsAt().startsWith ("roll-notes") && ! L.ring().isEmpty() && ! r->contains ("dragged about"))
            {
                // the piano roll's window dragged about: on every frame, are the outlines where the notes are?
                struct Drag
                {
                    std::unique_ptr<juce::VBlankAttachment> frames;
                    juce::Point<int> home, ring;
                    int n = 0, off = 0, late = 0;
                    double ms = 0;
                };
                auto d = std::make_shared<Drag>();
                d->home = w->getPosition();
                d->ring = L.ring().getPosition();
                d->frames = std::make_unique<juce::VBlankAttachment> (self.getComponent(), [self, w, d, r, next, tries]
                {
                    // (attached after the card: it has had its turn, and the frame is drawn next)
                    auto& P = self->lessonPanel;
                    const auto miss = (P.ring().getPosition() - d->ring) - (w->getPosition() - d->home);
                    const int px = std::max (std::abs (miss.x), std::abs (miss.y));
                    d->off = std::max (d->off, px);
                    d->late += px > 0 ? 1 : 0;
                    if (++d->n <= 40)
                    {
                        w->setTopLeftPosition (d->home + juce::Point<int> (-(d->n % 20) * 2, (d->n % 20)));
                        return;
                    }
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 100; ++i)
                        P.tick();
                    *r << "piano roll dragged about for 40 frames: outlines off on " << d->late << ", at most " << d->off << " px; finding them takes "
                       << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 100, 3) << " ms\n";
                    w->setTopLeftPosition (d->home);
                    juce::MessageManager::callAsync ([d, next, tries] { d->frames.reset(); (*next) (tries); });
                    d->n = -1000000;
                });
                return;
            }
            if (part >= 0 && tries < 160)
            {
                const bool points = ! L.ring().isEmpty();
                *r << "step " << step + 1 << " part " << part + 1 << ": points at " << L.pointsAt().substring (0, 60) << (points ? "" : "  NOTHING THERE")
                   << (points && L.ring().intersects (L.cardBounds()) ? "  (the card covers some of it)" : "") << "\n";
                shot (juce::String (step + 1).paddedLeft ('0', 2) + "-" + juce::String (part + 1));
                const int was = part, outlined = L.outlines();
                const bool hint = L.pointsAt().startsWith ("roll-notes:") || L.pointsAt().startsWith ("rack-cells:");
                L.showMe();
                if (hint && L.stepIndex() == step) // (done: the outlines stay until Next)
                    *r << "  done, outlines " << outlined << " -> " << L.outlines() << (L.outlines() < outlined ? "  GONE" : "") << "\n";
                if (step + 1 == L.stepCount() || L.partIndex() == was)
                    juce::Timer::callAfterDelay (250, [self, next, r, step, was, tries]
                    {
                        if (self == nullptr)
                            return;
                        auto& P = self->lessonPanel;
                        P.tick();
                        if (P.partIndex() == was)
                        {
                            if (step + 1 == P.stepCount())
                                return (*next) (1000); // (saving and exporting are the user's)
                            *r << "  THE EXAMPLE DID NOT DO IT\n";
                            P.go (step + 1);
                        }
                        (*next) (tries + 1);
                    });
                else
                    juce::Timer::callAfterDelay (120, [next, tries] { (*next) (tries + 1); });
                return;
            }
            if (tries < 1000 && step + 1 < L.stepCount())
            {
                if (L.outlines() > 0)
                    shot (juce::String (step + 1).paddedLeft ('0', 2) + "-done");
                L.go (step + 1);
                juce::Timer::callAfterDelay (120, [next, tries] { (*next) (tries + 1); });
                return;
            }
            *r << "finished at step " << step + 1 << " of " << L.stepCount() << ", " << js::get (self->state.project(), "clips").size() << " clips, mode " << js::get (self->state.project(), "mode").toString() << "\n";
            self->live.stop();
            dir.getChildFile ("beatbench-lesson-selftest.txt").replaceWithText (*r);
            juce::JUCEApplicationBase::quit();
        };
        juce::Timer::callAfterDelay (1500, [self, shot, r, next]
        {
            if (self == nullptr)
                return;
            self->live.stop();
            self->state.restore (model::projectToJson (model::blank (16, 120)));
            for (auto w : { "rack", "roll", "mix", "list" }) // (closed: the card has to say how to open them)
                if (self->workspace.layout().win (w).open)
                    self->workspace.layout().close (w);
            self->workspace.resized();
            {
                // --size 760x600: in a window that small
                const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
                if (const int i = args.indexOf ("--size"); i >= 0 && i + 1 < args.size())
                    if (auto* top = self->getTopLevelComponent())
                        top->setSize (args[i + 1].upToFirstOccurrenceOf ("x", false, false).getIntValue(), args[i + 1].fromFirstOccurrenceOf ("x", false, false).getIntValue());
            }
            self->lesson ({});
            juce::Timer::callAfterDelay (300, [self, shot, r, next]
            {
                if (self == nullptr)
                    return;
                shot ("00-pick");
                auto genre = juce::String ("trap");
                for (auto& a : juce::JUCEApplicationBase::getCommandLineParameterArray())
                    if (a.startsWith ("--genre="))
                        genre = a.fromFirstOccurrenceOf ("=", false, false);
                *r << "genre " << genre << "\n";
                self->lesson (genre);
                (*next) (0);
            });
        });
    }
    // Beatbench.exe --hear-selftest <song>: the song is dropped on the assistant, and "Make a beat like it" is pressed;
    // the report goes to %TEMP%\\beatbench-hear-selftest.txt with pictures
    if (const int i = args.indexOf ("--hear-selftest"); i >= 0 && i + 1 < args.size())
    {
        const auto song = args[i + 1].unquoted();
        juce::Component::SafePointer<MainComponent> self (this);
        const auto shot = [self] (const juce::String& name)
        {
            juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-hear-" + name + ".png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
        };
        juce::Timer::callAfterDelay (1500, [self, song, shot]
        {
            if (self == nullptr)
                return;
            if (! self->showAssistant)
                self->setSidePanels (self->showBrowser, true);
            const auto c = self->assistant.getBounds().getCentre();
            self->fileDragMove ({ song }, c.x, c.y);
            shot ("drag");
            const int sounds = js::get (self->state.project(), "channels").size();
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            self->filesDropped ({ song }, c.x, c.y);
            auto wait = std::make_shared<std::function<void (int)>>();
            *wait = [self, wait, shot, t0, sounds] (int left)
            {
                if (self == nullptr)
                    return;
                if (self->assistant.isHearing() && left > 0)
                    return juce::Timer::callAfterDelay (50, [wait, left] { (*wait) (left - 1); });
                juce::String r;
                r << "heard after " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0) << " ms\n" << self->assistant.lastReply() << "\n\nchannels " << sounds << " -> " << js::get (self->state.project(), "channels").size() << "\n";
                shot ("heard");
                self->assistant.pressNext (0);
                r << self->assistant.lastReply() << "\ntempo " << js::get (self->state.project(), "bpm").toString() << "\n";
                shot ("made");
                juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-hear-selftest.txt").replaceWithText (r);
                juce::JUCEApplication::getInstance()->systemRequestedQuit();
            };
            (*wait) (600);
        });
    }
    // Beatbench.exe --assist-selftest: the built-in helper (whatever provider is set up) answers "make a trap beat"
    // and "where is the mixer?"; the report goes to %TEMP%\beatbench-assist-selftest.txt with a picture
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--assist-selftest"))
    {
        // --assist-local=<url>: a local model at that address answers instead (tools/fake-llm-server.py)
        juce::String localUrl;
        for (auto& arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
            if (arg.startsWith ("--assist-local="))
                localUrl = arg.fromFirstOccurrenceOf ("=", false, false);
        // --assist-offline=<folder>: the offline AI in that folder answers, and is asked harder things
        for (auto& arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
            if (arg.startsWith ("--assist-offline="))
            {
                offlineAi->ai.useFolder (juce::File (arg.fromFirstOccurrenceOf ("=", false, false).unquoted()));
                assistant.setting = [this] (const juce::String& k) { return k == "aiProvider" ? juce::var ("offline") : settings.get (k); };
            }
        assistant.makeProvider = [localUrl]
        {
            return localUrl.isEmpty() ? std::unique_ptr<assistant::Provider>() : assistant::makeProvider ({ "local", {}, {}, localUrl, 10000 });
        };
        assistant.providerName = [localUrl] { return localUrl.isEmpty() ? juce::String() : juce::String ("Local model"); };
        assistant.refreshMode();
        juce::Component::SafePointer<MainComponent> self (this);
        // each question waits until its answer is in (a provider answers on another thread)
        auto ask = std::make_shared<std::function<void (juce::String, std::function<void()>)>>();
        *ask = [self, ask] (juce::String q, std::function<void()> then)
        {
            if (self == nullptr)
                return;
            self->assistant.send (q);
            auto wait = std::make_shared<std::function<void (int)>>();
            *wait = [self, wait, then] (int left)
            {
                if (self == nullptr)
                    return;
                if (self->assistant.isBusy() && left > 0)
                    return juce::Timer::callAfterDelay (100, [wait, left] { (*wait) (left - 1); });
                then();
            };
            (*wait) (300);
        };
        juce::Timer::callAfterDelay (1500, [self, ask]
        {
            if (self == nullptr)
                return;
            if (! self->showAssistant)
                self->setSidePanels (self->showBrowser, true);
            if (juce::JUCEApplicationBase::getCommandLineParameters().contains ("--assist-offline="))
            {
                auto report = std::make_shared<juce::String>();
                auto next = std::make_shared<std::function<void (int)>>();
                *next = [self, ask, report, next] (int i)
                {
                    static const juce::StringArray qs { "honestly the bass is drowning out the tune whenever they play together", "do the same to the chords but even more this time please", "turn up the kick",
                                                        "could the melody be on a flute, a bit quieter, and the whole thing slower", "what makes a lofi beat feel so relaxed compared to other styles?" };
                    if (i == qs.size())
                    {
                        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
                        dir.getChildFile ("beatbench-assist-offline.txt").replaceWithText (*report);
                        juce::FileOutputStream out (dir.getChildFile ("beatbench-assist-offline.png"));
                        out.setPosition (0);
                        out.truncate();
                        juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                        juce::JUCEApplicationBase::quit();
                        return;
                    }
                    const auto begun = juce::Time::getMillisecondCounter();
                    (*ask) (qs[i], [self, report, next, i, begun]
                    {
                        *report << qs[i] << "\n   " << juce::String ((juce::Time::getMillisecondCounter() - begun) / 1000.0, 1) << " s: " << self->assistant.lastReply().replace ("\n", " | ") << "\n";
                        (*next) (i + 1);
                    });
                };
                (*next) (0);
                return;
            }
            auto r = std::make_shared<juce::String>();
            const int pats = js::get (self->state.project(), "patterns").getArray()->size();
            *r << "answered by: " << (self->assistant.providerName() .isEmpty() ? juce::String ("the built-in helper") : self->assistant.providerName()) << "\n";
            (*ask) ("make a trap beat", [self, ask, r, pats]
            {
                *r << "beat reply: " << self->assistant.lastReply().replace ("\n", " | ") << "\n";
                *r << "patterns: " << pats << " -> " << js::get (self->state.project(), "patterns").getArray()->size() << "\n";
                *r << "current: " << js::get (model::curPat (self->state.project()), "name").toString() << ", tempo " << js::get (self->state.project(), "bpm").toString() << "\n";
                *r << "rack open: " << (self->workspace.layout().win ("rack").open ? "yes" : "no") << "\n";
                (*ask) ("where is the mixer?", [self, r]
                {
                    *r << "mixer reply: " << self->assistant.lastReply().replace ("\n", " | ") << "\n";
            juce::Timer::callAfterDelay (900, [self, r = *r]() mutable
            {
                if (self == nullptr)
                    return;
                auto* t = ui::findGuide (*self, "btn-mix");
                r << "tour running: " << (self->tour.isRunning() ? "yes" : "no") << ", btn-mix found: " << (t != nullptr ? "yes" : "no") << "\n";
                const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
                dir.getChildFile ("beatbench-assist-selftest.txt").replaceWithText (r);
                juce::FileOutputStream out (dir.getChildFile ("beatbench-assist-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), out);
                out.flush();
                // and Settings > Assistant
                self->tour.end();
                self->settingsPanel.showSection ("asst");
                self->settingsPanel.setVisible (true);
                self->settingsPanel.toFront (false);
                juce::Timer::callAfterDelay (400, [self]
                {
                    if (self == nullptr)
                        return;
                    juce::FileOutputStream o2 (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-assist-settings.png"));
                    o2.setPosition (0);
                    o2.truncate();
                    juce::PNGImageFormat().writeImageToStream (self->createComponentSnapshot (self->getLocalBounds()), o2);
                    o2.flush();
                    // each provider's block, from a throwaway settings file (yours are left alone)
                    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-assist-settings.json");
                    tmp.deleteFile();
                    model::Settings s (tmp);
                    for (auto k : { "gemini", "claude", "local", "offline" })
                    {
                        s.set ("aiProvider", k);
                        ui::AssistantSettings a (s);
                        a.setSize (640, a.idealHeight());
                        juce::Image img (juce::Image::ARGB, 640, a.idealHeight(), true);
                        {
                            juce::Graphics g (img);
                            g.fillAll (ui::colours::bg1);
                            a.paintEntireComponent (g, false);
                        }
                        juce::FileOutputStream o3 (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-assist-" + juce::String (k) + ".png"));
                        o3.setPosition (0);
                        o3.truncate();
                        juce::PNGImageFormat().writeImageToStream (img, o3);
                    }
                    tmp.deleteFile();
                    juce::JUCEApplicationBase::quit();
                });
            });
                });
            });
        });
    }
    // Beatbench.exe --rec-selftest: the audio input as the app opens it: the device, its input channels
    // and the loudest level on each over 4 s, plus what the recorder captured; to %TEMP%\beatbench-rec-selftest.txt
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--rec-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (2000, [self]
        {
            if (self == nullptr)
                return;
            for (int c = 0; c < 8; ++c)
                self->engine.getChannelPeak (c);
            self->engine.startRecording();
            juce::Timer::callAfterDelay (4000, [self]
            {
                if (self == nullptr)
                    return;
                self->engine.stopRecording();
                std::vector<float> got, got2;
                self->engine.takeRecorded (got, got2);
                int chosen = 0;
                got = pickInput (got, got2, chosen);
                juce::String r;
                auto* d = self->deviceManager.getCurrentAudioDevice();
                r << "device: " << (d ? d->getTypeName() + " / " + d->getName() : juce::String ("none")) << "\n";
                if (d != nullptr)
                {
                    const auto names = d->getInputChannelNames();
                    const auto active = d->getActiveInputChannels();
                    r << "inputs on the device: " << names.joinIntoString (", ") << "\n";
                    r << "inputs open: " << active.toString (2) << " (bits, lowest = first)\n";
                    r << "rate " << d->getCurrentSampleRate() << ", block " << d->getCurrentBufferSizeSamples()
                      << ", latency in " << d->getInputLatencyInSamples() << " out " << d->getOutputLatencyInSamples() << "\n";
                }
                r << "channels in the callback: " << self->engine.getInputCount() << "\n";
                for (int c = 0; c < self->engine.getInputCount() && c < 8; ++c)
                {
                    const float p = self->engine.getChannelPeak (c);
                    r << "  input " << (c + 1) << " peak " << juce::String (juce::Decibels::gainToDecibels (p, -150.0f), 1) << " dB\n";
                }
                float pk = 0;
                for (auto v : got)
                    pk = std::max (pk, std::abs (v));
                r << "recorded: " << juce::String (static_cast<double> (got.size()) / std::max (1.0, self->engine.getSampleRate()), 2) << " s, peak "
                  << juce::String (juce::Decibels::gainToDecibels (pk, -150.0f), 1) << " dB, from " << (chosen == 0 ? juce::String ("both inputs") : "input " + juce::String (chosen)) << "\n";
                // then each microphone on the PC, opened beside the audio device for 2 s
                const auto names = self->micNames();
                r << "windows inputs: " << names.size() << "\n";
                auto next = std::make_shared<std::function<void (int, juce::String)>>();
                *next = [self, names, next] (int k, juce::String rep)
                {
                    if (self == nullptr)
                        return;
                    if (k >= std::min (6, names.size()))
                    {
                        self->closeMic();
                        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-rec-selftest.txt").replaceWithText (rep);
                        juce::JUCEApplicationBase::quit();
                        return;
                    }
                    const auto err = self->openMic (names[k]);
                    self->engine.getInputPeak();
                    self->engine.startRecording();
                    juce::Timer::callAfterDelay (2000, [self, names, next, k, rep, err] () mutable
                    {
                        if (self == nullptr)
                            return;
                        self->engine.stopRecording();
                        std::vector<float> a, b;
                        self->engine.takeRecorded (a, b);
                        const float pk = self->engine.getInputPeak();
                        rep << "  " << names[k] << ": ";
                        if (err.isNotEmpty())
                            rep << "couldn't open (" << err << ")\n";
                        else
                            rep << juce::String (self->mic->getCurrentSampleRate(), 0) << " Hz, " << self->mic->getInputChannelNames().size() << " ch, latency "
                                << self->mic->getInputLatencyInSamples() << ", got " << juce::String (a.size() / std::max (1.0, self->mic->getCurrentSampleRate()), 2)
                                << " s, peak " << juce::String (juce::Decibels::gainToDecibels (pk, -150.0f), 1) << " dB\n";
                        self->closeMic();
                        (*next) (k + 1, rep);
                    });
                };
                (*next) (0, r);
            });
        });
    }
    // Beatbench.exe --voc-selftest: a sung-like take (with a second of room noise) on a new vocal track
    // with auto-tune, a harmony and noise cancel on; waits for it to be processed and reports to
    // %TEMP%\beatbench-voc-selftest.txt, with a picture of the window in beatbench-voc-selftest.png
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--voc-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            if (! self->workspace.layout().win ("voc").open)
                self->workspace.toggle ("voc");
            const double sr = 48000;
            juce::Random rng (7);
            std::vector<float> raw (static_cast<size_t> (sr * 3)), pre (static_cast<size_t> (sr));
            double ph = 0;
            for (size_t i = 0; i < raw.size(); ++i)
            {
                const double t = static_cast<double> (i) / sr, f0 = 220 * std::pow (2.0, (t < 1 ? 0 : t < 2 ? 4 : 7) / 12.0) * (1 + .012 * std::sin (2 * juce::MathConstants<double>::pi * 5 * t));
                ph += 2 * juce::MathConstants<double>::pi * f0 / sr;
                const double env = std::min (1.0, t / .05) * std::min (1.0, (3 - t) / .1);
                raw[i] = static_cast<float> (env * .3 * (std::sin (ph) + .5 * std::sin (2 * ph) + .25 * std::sin (3 * ph)) + .004 * (rng.nextFloat() - .5));
            }
            for (auto& v : pre)
                v = .004f * (rng.nextFloat() - .5f);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            self->addTake (raw, sr, {}, pre, "Selftest take");
            juce::String takeId, chId;
            for (auto& t : *js::get (self->state.project(), "takes").getArray())
                takeId = js::get (t, "id").toString(), chId = js::get (t, "ch").toString();
            self->edit ([chId] (juce::var& S)
            {
                auto vox = js::get (model::chan (S, chId), "vox");
                js::set (js::get (vox, "tune"), "on", true);
                js::set (js::get (vox, "tune"), "speed", 0.0);
                js::set (js::get (vox, "harm"), "a", "+3");
                js::set (js::get (vox, "clean"), "on", true);
            });
            const std::function<void (juce::String)> finish0 = [self] (juce::String r)
            {
                if (self == nullptr)
                    return;
                self->vocalView.refresh();
                const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
                dir.getChildFile ("beatbench-voc-selftest.txt").replaceWithText (r);
                juce::FileOutputStream out (dir.getChildFile ("beatbench-voc-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (shotOf (self->vocalView), out);
                out.flush();
                // the Voice tab too (the pitch/size pad)
                self->vocalView.showTabFor ("voc-pad");
                juce::FileOutputStream out2 (dir.getChildFile ("beatbench-voc-voice.png"));
                out2.setPosition (0);
                out2.truncate();
                juce::PNGImageFormat().writeImageToStream (self->vocalView.createComponentSnapshot (self->vocalView.getLocalBounds()), out2);
                out2.flush();
                juce::JUCEApplicationBase::quit();
            };
            // --takeplay: a take's play button shows Stop while it plays, stops it when pressed again, and
            // deleting the take stops it (%TEMP%\beatbench-takeplay.txt)
            const auto takePlayTest = [self, finish0] (juce::String r)
            {
                const auto id = js::get (js::get (self->state.project(), "takes")[0], "id").toString();
                const auto buttonText = [self]
                {
                    std::function<juce::String (juce::Component&)> find = [&find] (juce::Component& c) -> juce::String
                    {
                        if (c.getComponentID() == "take-play")
                            if (auto* b = dynamic_cast<juce::Button*> (&c))
                                return b->getButtonText() == juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xa0")) ? "Stop" : "Play";
                        for (auto* k : c.getChildren())
                            if (const auto t = find (*k); t.isNotEmpty())
                                return t;
                        return {};
                    };
                    return find (self->vocalView);
                };
                juce::String t;
                self->vocalView.refresh();
                t << "before: button " << buttonText() << "\n";
                self->vocalView.onPlayTake (id);
                t << "pressed: playing " << (self->vocalView.isTakePlaying (id) ? "yes" : "no") << ", button " << buttonText() << "\n";
                self->vocalView.onPlayTake (id);
                juce::Timer::callAfterDelay (200, [self, id, t, r, finish0, buttonText]() mutable
                {
                    if (self == nullptr)
                        return;
                    t << "pressed again: playing " << (self->vocalView.isTakePlaying (id) ? "yes" : "no") << " (sound " << (self->engine.isClipPlaying() ? "on" : "off") << "), button " << buttonText() << "\n";
                    self->vocalView.onPlayTake (id);
                    std::function<juce::Button* (juce::Component&)> findDel = [&findDel] (juce::Component& c) -> juce::Button*
                    {
                        if (c.getComponentID() == "take-del")
                            return dynamic_cast<juce::Button*> (&c);
                        for (auto* k : c.getChildren())
                            if (auto* b = findDel (*k))
                                return b;
                        return nullptr;
                    };
                    const bool before = self->engine.isClipPlaying();
                    if (auto* del = findDel (self->vocalView))
                        del->triggerClick();
                    juce::Timer::callAfterDelay (400, [self, t, r, finish0, before]() mutable
                    {
                        if (self == nullptr)
                            return;
                        t << "played again, then deleted: playing before " << (before ? "yes" : "no") << ", after " << (self->engine.isClipPlaying() ? "yes" : "no")
                          << " (takes left " << js::get (self->state.project(), "takes").size() << ", playingTake '" << self->playingTake << "')\n";
                        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-takeplay.txt").replaceWithText (t);
                        juce::JUCEApplicationBase::quit();
                    });
                });
            };
            // --vocdel: then the vocal channel is deleted in the rack while the song plays
            const std::function<void (juce::String)> finish = [self, finish0, takePlayTest] (juce::String r)
            {
                if (self != nullptr && juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--takeplay"))
                    return takePlayTest (r);
                if (self == nullptr || ! juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--vocdel"))
                    return finish0 (r);
                const auto chId = js::get (js::get (self->state.project(), "takes")[0], "ch").toString();
                if (! self->live.isPlaying())
                    self->togglePlay();
                // the take's x in the vocal studio (a click message, as the button gets), then the channel in the rack
                std::function<juce::Button* (juce::Component&)> findDel = [&findDel] (juce::Component& c) -> juce::Button*
                {
                    if (c.getComponentID() == "take-del")
                        return dynamic_cast<juce::Button*> (&c);
                    for (auto* k : c.getChildren())
                        if (auto* b = findDel (*k))
                            return b;
                    return nullptr;
                };
                if (auto* del = findDel (self->vocalView))
                    del->triggerClick();
                juce::Timer::callAfterDelay (500, [self, chId] { if (self != nullptr) self->rack.deleteChannel (chId); });
                juce::Timer::callAfterDelay (2000, [self, finish0, r]() mutable
                {
                    if (self == nullptr)
                        return;
                    r << "after deleting the vocal channel: takes " << (js::get (self->state.project(), "takes").isArray() ? js::get (self->state.project(), "takes").getArray()->size() : 0)
                      << ", audio clips ";
                    int n = 0;
                    for (auto& k : *js::get (self->state.project(), "clips").getArray())
                        n += js::truthy (js::get (k, "a")) ? 1 : 0;
                    r << n << ", still running\n";
                    finish0 (r);
                });
            };
            auto poll = std::make_shared<std::function<void (int)>>();
            *poll = [self, takeId, t0, n = raw.size(), poll, finish] (int left)
            {
                if (self == nullptr)
                    return;
                const auto a = vocals::VocalProcessor::shared().audioFor (takeId);
                const auto i = vocals::VocalProcessor::shared().info (takeId);
                const bool done = a != nullptr && ! a->right.empty() && i.has_value();
                if (! done && left > 0)
                {
                    juce::Timer::callAfterDelay (250, [poll, left] { (*poll) (left - 1); });
                    return;
                }
                float pk = 0;
                if (a != nullptr)
                    for (auto v : a->raw)
                        pk = std::max (pk, std::abs (v));
                juce::String r;
                r << "takes: " << js::get (self->state.project(), "takes").getArray()->size() << "\n"
                  << "clips: " << js::get (self->state.project(), "clips").getArray()->size() << "\n"
                  << "processed: " << (done ? "yes" : "no") << " in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000, 1) << " s\n"
                  << "length: " << (a != nullptr ? (int) a->raw.size() : 0) << " of " << (int) n << "\n"
                  << "stereo: " << (a != nullptr && ! a->right.empty() ? "yes" : "no") << "\n"
                  << "peak: " << juce::String (pk, 3) << "\n"
                  << "noise: " << (i ? juce::String (i->clean.db, 1) + " dB from " + i->clean.src : juce::String ("-")) << "\n";
                self->vocalView.detectKey();
                const auto tune = js::get (js::get (model::chan (self->state.project(), js::get (js::get (self->state.project(), "takes")[0], "ch")), "vox"), "tune");
                r << "detected: " << js::get (tune, "key").toString() << " " << js::get (tune, "scale").toString() << "\n";
                // a note moved up two semitones, as a drag in the pitch graph does
                const auto segs = i ? dsp::vdsp::segments (i->curve) : std::vector<dsp::vdsp::Segment>();
                r << "notes: " << (int) segs.size() << "\n";
                if (segs.empty())
                    return finish (r);
                const auto sgm = segs.front();
                const int mid = (sgm.a + sgm.b) / 2;
                const double before = i->curve.shift.size() > (size_t) mid ? i->curve.shift[(size_t) mid] : 0.0;
                self->edit ([takeId, sgm] (juce::var& S)
                {
                    auto e = js::object();
                    js::set (e, "a", sgm.a);
                    js::set (e, "b", sgm.b);
                    js::set (e, "d", 2);
                    js::set (model::take (S, takeId), "edits", juce::Array<juce::var> { e });
                });
                auto wait = std::make_shared<std::function<void (int)>>();
                *wait = [self, takeId, mid, before, r, wait, finish] (int left) mutable
                {
                    if (self == nullptr)
                        return;
                    const auto j = vocals::VocalProcessor::shared().info (takeId);
                    const double after = j && j->curve.shift.size() > (size_t) mid ? j->curve.shift[(size_t) mid] : before;
                    if (std::abs (after - before - 2) > .25 && left > 0)
                        return juce::Timer::callAfterDelay (250, [wait, left] { (*wait) (left - 1); });
                    r << "note moved: " << juce::String (after - before, 2) << " st\n";
                    finish (r);
                };
                (*wait) (60);
            };
            juce::Timer::callAfterDelay (250, [poll] { (*poll) (120); });
        });
    }
    // Beatbench.exe --sc-selftest: the sidechain on with the Clean low end preset, its window open; a
    // picture to %TEMP%\beatbench-sc-selftest.png
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--sc-selftest"))
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (1500, [self]
        {
            if (self == nullptr)
                return;
            if (! self->workspace.layout().win ("sc").open)
                self->workspace.toggle ("sc");
            self->edit ([] (juce::var& S)
            {
                model::ascEnsure (S);
                auto a = js::get (S, "asc");
                js::set (a, "on", true);
                js::set (a, "band", "low");
                js::set (a, "xover", 160);
                js::set (a, "amt", 1.0);
            });
            // Preview: a kick and a held chord through the settings; the playhead follows it
            self->selfTestPeak = 0.0f;
            self->sidechainView.onPreview (true);
            juce::Timer::callAfterDelay (1700, [self]
            {
                if (self == nullptr)
                    return;
                const auto n = self->live.ascNow();
                juce::String rep;
                rep << "previewing: " << (self->live.ascPreviewing() ? "yes" : "no") << ", peak " << juce::String (self->selfTestPeak, 3)
                    << ", dip now: " << (n.valid ? "phase " + juce::String (n.phase, 2) + " level " + juce::String (n.lvl, 2) : juce::String ("none")) << ", step " << n.step << "\n";
                self->togglePlay(); // playing stops the preview
                juce::Timer::callAfterDelay (300, [self, rep]
                {
                    if (self == nullptr)
                        return;
                    const auto r2 = rep + "after Play: previewing " + (self->live.ascPreviewing() ? "yes" : "no") + "\n";
                    if (self->live.isPlaying())
                        self->togglePlay();
                    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-sc-selftest.txt").replaceWithText (r2);
                    juce::JUCEApplicationBase::quit();
                });
            });
            juce::Timer::callAfterDelay (1400, [self]
            {
                if (self == nullptr)
                    return;
                juce::FileOutputStream out (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("beatbench-sc-selftest.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (self->sidechainView.createComponentSnapshot (self->sidechainView.getLocalBounds()), out);
                out.flush();
            });
        });
    }
    // the audio device opens once the window is on screen (opening it takes about half a second, and the
    // window waited for it): after the first paint, or in 300 ms whichever comes first
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (300, [self] { if (self != nullptr) self->startAudio(); });
    }
    if (persist)
    {
        // the MIDI inputs (the self-tests leave your devices alone)
        juce::StringArray off;
        if (auto* a = settings.get ("midiOff").getArray())
            for (auto& x : *a)
                off.add (x.toString());
        liveMidi.setDisabled (off);
    }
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
        // changes since the file was saved (the autosave keeps them across restarts)
        const auto stored = settings.get ("savedHash").toString(); // (none yet after an update: taken as saved)
        savedHash = projectFile != juce::File() && stored.isNotEmpty() ? stored.getLargeIntValue() : projectHash();
        modified = projectHash() != savedHash;
        updateTitle();
        clearOldBattles();
    }
    lastBackup = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (30);
    screen = std::make_unique<juce::VBlankAttachment> (this, [this] { onScreen(); });
    updatePinDots();
    setSize (1560, 900); // below about 1500 px the toolbar wraps onto a second row
}

MainComponent::~MainComponent()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (&viewportPan);
    offlineAi->onInstalled = nullptr;
    pluginWindows.clear(); // plug-in editors go before their plug-ins
    partListenAlive->store (-1); // a part preview still rendering stops
    if (autopilotStop != nullptr)
        autopilotStop->store (true);
    autopilotPool.removeAllJobs (true, 10000);
    juce::Desktop::getInstance().removeGlobalMouseListener (&learnClicks);
    closeMic();
    if (persist)
    {
        if (autosaveDue > 0)
            autosaveNow();
        platform::finishSaves();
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
    engine::Instruments::shared().close();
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

    {
        // the audio engine, live: how hard it works (above 100% it can't keep up: gaps), its gaps, its setting
        const auto [avg, peak] = live.takeLoad();
        text << "\n\nEngine load: " << juce::roundToInt (avg * 100) << "% average, " << juce::roundToInt (peak * 100)
             << "% peak (of real time; above 100% it can't keep up)\nShort blocks (gaps): " << live.underruns()
             << "   Engine setting: " << settings.get ("engine").toString() << "   Render-ahead: " << juce::String (live.aheadTime() * 1000, 1) << " ms"
             << "\nCPU: " << juce::SystemStats::getCpuModel() << ", " << juce::SystemStats::getNumPhysicalCpus() << " cores, "
             << juce::SystemStats::getCpuSpeedInMegahertz() << " MHz";
    }
    text << "\n\nASIO in this build: "
         << (JUCE_ASIO ? "yes, headers " BB_ASIO_SOURCE : "no (BB_ASIO=OFF, WASAPI only)");
    debugView.setDeviceText (text);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    updateDeviceLabel();
    saveDeviceState();
    applyAhead();
}

juce::StringArray MainComponent::micNames()
{
    if (wasapi == nullptr)
        wasapi.reset (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
    if (wasapi == nullptr)
        return {};
    wasapi->scanForDevices();
    return wasapi->getDeviceNames (true);
}

void MainComponent::closeMic()
{
    engine.setExternalInput (false, false);
    if (mic != nullptr)
    {
        mic->stop();
        mic->close();
        mic.reset();
    }
}

juce::String MainComponent::openMic (const juce::String& name)
{
    closeMic();
    if (! micNames().contains (name))
        return name + " isn't connected";
    mic.reset (wasapi->createDevice ({}, name));
    if (mic == nullptr)
        return name + " couldn't be opened";
    // the playback rate when the mic has it, so monitoring can pass straight through
    const double want = engine.getSampleRate();
    double rate = mic->getAvailableSampleRates().contains (want) ? want : 0.0;
    if (rate <= 0 && ! mic->getAvailableSampleRates().isEmpty())
        rate = mic->getAvailableSampleRates()[0];
    juce::BigInteger ins;
    ins.setRange (0, std::min (2, mic->getInputChannelNames().size()), true);
    const auto err = mic->open (ins, {}, rate, mic->getDefaultBufferSize());
    if (err.isNotEmpty())
    {
        mic.reset();
        return err;
    }
    engine.setExternalInput (true, std::abs (mic->getCurrentSampleRate() - want) < 1);
    mic->start (&micCallback);
    return {};
}

void MainComponent::updateMic()
{
    if (juce::JUCEApplicationBase::getCommandLineParameterArray().contains ("--rec-selftest"))
        return; // the self-test opens each mic itself
    const auto name = settings.get ("recInput").toString();
    const bool want = name.isNotEmpty() && (vocalRecording || vocalView.isShowing());
    if (vocalRecording && mic != nullptr)
        return; // never switched in the middle of a take
    if (! want)
    {
        if (mic != nullptr)
            closeMic();
        return;
    }
    if (mic != nullptr && mic->getName() == name && mic->isPlaying())
        return;
    // tried again every few seconds while it can't open (unplugged, in use)
    static double lastTry = 0;
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastTry < 3000 && micError.isNotEmpty())
        return;
    lastTry = now;
    micError = openMic (name);
}

void MainComponent::watchFeedback()
{
    // the newest input of the take (the louder input when there are two)
    const auto& a = vrec.counting ? vrec.pre : vrec.raw;
    const auto& b = vrec.counting ? vrec.pre2 : vrec.raw2;
    constexpr int n = 4096;
    const auto rmsOf = [] (const std::vector<float>& v) { double s = 0; for (size_t i = v.size() - n; i < v.size(); ++i) s += v[i] * v[i]; return s; };
    if (a.size() < n)
        return;
    const auto& src = b.size() >= n && rmsOf (b) > rmsOf (a) ? b : a;
    const double sr = mic != nullptr ? mic->getCurrentSampleRate() : std::max (8000.0, engine.getSampleRate());
    if (! feedbackWatch.update (vocals::howl (src.data() + src.size() - n, n, sr), 8.0 / 30) || feedbackSaid)
        return;
    feedbackSaid = true; // (once a take)
    const bool wasMonitoring = static_cast<bool> (settings.get ("vocMon"));
    if (wasMonitoring)
    {
        settings.set ("vocMon", false); // the monitor can be what feeds back: off at once
        engine.setMonitoring (false);
        vocalView.refresh();
    }
    toast.show ("Feedback: the mic is hearing the speakers (a howl at " + juce::String (juce::roundToInt (feedbackWatch.frequency())) + " Hz). "
                + (wasMonitoring ? juce::String ("Monitoring is off now. ") : juce::String())
                + "Use headphones or turn the speakers down; if your audio interface monitors the mic itself (a Direct monitor switch or a MIX knob), turn that towards the computer.");
}

juce::int64 MainComponent::projectHash() const { return model::projectToJson (state.project()).hashCode64(); }

void MainComponent::markSaved()
{
    savedHash = projectHash();
    if (persist)
        settings.set ("savedHash", juce::String (savedHash));
    modified = false;
    updateTitle();
}

void MainComponent::updateTitle()
{
    const auto t = (projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + (modified ? " *" : "") + " - Beatbench";
    auto* top = getTopLevelComponent();
    if (t == shownTitle || top == nullptr || top == this) // (not in its window yet: the timer tries again)
        return;
    shownTitle = t;
    top->setName (t);
}

void MainComponent::onScreen()
{
    movePlayheadsSmoothly();
    // what changed is drawn with this picture of the screen. Left to itself, Windows asks for it only when no mouse movement
    // or other message waits, so it came a picture or more later
    if (auto* p = getPeer())
        platform::drawNow (p->getNativeHandle());
}

void MainComponent::movePlayheadsSmoothly()
{
    if (! live.isPlaying())
        return;
    const double now = juce::Time::getMillisecondCounterHiRes(), dt = (now - smoothAt) / 1000;
    if (dt * 1000 < (mixerView.light ? 30.0 : 11.0)) // (a 144 Hz screen: every second picture)
        return;
    // the sound arrives in blocks of about 10 ms: the clock runs on between them and is pulled gently to what is heard
    const double heard = live.currentStep(), ran = smoothStep + dt / std::max (1e-3, live.secondsPerStep());
    smoothStep = smoothAt <= 0 || dt > .25 || std::abs (heard - ran) > .75 ? heard : ran + (heard - ran) * .15;
    smoothAt = now;
    movePlayheads();
}

void MainComponent::movePlayheads()
{
    const bool on = live.isPlaying();
    const double step = heardStep();
    if (workspace.layout().win ("rack").open)
        rack.setPlayStep (on, step);
    if (workspace.layout().win ("roll").open)
        roll.setPlayPos (on, step, playlist.follow);
    if (workspace.layout().win ("list").open)
        playlist.movePlayhead();
}

void MainComponent::timerCallback()
{
    // undo back to the saved state clears the * (checked now and then: it costs a project's text)
    if (modified && ++titleTick % 60 == 0 && projectHash() == savedHash)
    {
        modified = false;
        updateTitle();
    }
    if (shownTitle.isEmpty())
        updateTitle();
    updateMic();
    {
        // plug-ins the renderer has let go of are freed here, on the message thread
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        retiredPlugins.erase (std::remove_if (retiredPlugins.begin(), retiredPlugins.end(), [nowMs] (const auto& r) { return r.first < nowMs; }), retiredPlugins.end());
        retiredFx.erase (std::remove_if (retiredFx.begin(), retiredFx.end(), [nowMs] (const auto& r) { return r.first < nowMs; }), retiredFx.end());
        if ((! pluginVoices.empty() || ! fxSlots.empty()) && engine.getSampleRate() > 0 && engine.getSampleRate() != pluginRate)
            syncPlugins(); // a new sample rate: the plug-ins are made again for it
    }
    // the recording: emptied often, so takes can be as long as you like
    if (vocalRecording)
    {
        engine.takeRecorded (vrec.counting ? vrec.pre : vrec.raw, vrec.counting ? vrec.pre2 : vrec.raw2);
        if (++feedbackTick % 8 == 0)
            watchFeedback();
    }
    const auto peak = engine.getOutputPeak();
    selfTestPeak = std::max (selfTestPeak, peak);
    meterLevel = std::max (peak, meterLevel * 0.85f);
    if (! mixerView.light || (debugTick & 1) == 0)
        toolbar.setMeter (meterLevel, meterLevel);
    if (live.isPlaying())
    {
        // bar : beat : step of what is being heard
        const auto step = std::max (0.0, live.currentStep());
        const int s = static_cast<int> (step);
        toolbar.setPosition (juce::String (s / 16 + 1) + ":" + juce::String (s % 16 / 4 + 1) + ":" + juce::String (s % 4 + 1));
    }
    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        volumeHinted = false;
        state.endGesture(); // a knob drag or tempo drag is one undo step
    }
    debugView.setMeter (meterLevel);
    drainMidi();
    // the sidechain's autopilot keeps up with the beat (a moment after it changes)
    if (++autopilotTick >= 30)
    {
        autopilotTick = 0;
        const auto sig = sidechain::signature (state.project());
        if (sig.isEmpty())
            autopilotSig = {};
        else if (sig != autopilotSig)
        {
            autopilotWait = autopilotSig.isEmpty() ? 1 : 21; // the first at once, then after the edits settle
            autopilotSig = sig;
        }
    }
    if (autopilotWait > 0 && --autopilotWait == 0)
    {
        if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
            autopilotWait = 1; // (when it's let go)
        else
            runAutopilot();
    }
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (battle.isOn() && now >= nextLook)
    {
        nextLook = now + 1500;
        lookForKits();
    }
    if (persist && autosaveDue > 0 && now >= autosaveDue && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        autosaveNow();
    if (const int every = static_cast<int> (settings.get ("bkEvery")); persist && every > 0 && now - lastBackup >= every * 60000.0 - 500)
    {
        lastBackup = now;
        platform::saveLater (juce::String ("backup"), [json = model::projectToJson (state.project()), keep = static_cast<int> (settings.get ("bkKeep"))]
        {
            model::Backups (platform::getAppDataFile ("backups")).add (json, keep, false);
        });
    }
    {
        // playback gaps (the renderer fell behind: a slow or busy computer): first more room (Stable), then less
        // drawing (Light meters), then a word about what else is running. The user can switch back in Settings
        using Do = app::StutterWatch::Do;
        switch (stutter.check (juce::Time::getMillisecondCounterHiRes(), live.underruns(), live.isPlaying(), settings.get ("engine").toString() == "stable", settings.get ("meters").toString() == "light"))
        {
            case Do::nothing: break;
            case Do::stable:
                settings.set ("engine", "stable");
                applyAhead();
                toast.show ("Playback was stuttering, so the audio engine is now on Stable (more room for slower computers). Settings, Audio changes it.");
                break;
            case Do::light:
                settings.set ("meters", "light");
                toast.show ("Playback still stuttered, so meters and the spectrum now redraw less (Light), leaving more of the computer for the sound. Settings, Interface changes it.");
                break;
            case Do::tooBusy:
                toast.show ("Your computer is too busy to keep the sound clean. Close games and other heavy programs, and plug a laptop in.");
                break;
        }
    }
    if (++debugTick % 15 == 0 && debugWindow && debugWindow->isVisible())
        updateDeviceLabel(); // (the engine's live load in the Debug window)
    if (! live.isPlaying() || juce::Time::getMillisecondCounterHiRes() - smoothAt > 60) // (playing: onScreen moves them; hidden, no screen calls it)
    {
        smoothAt = 0;
        movePlayheads();
    }
    // while playing, the strips follow their automation (stopped, the mixer's own meters repaint what moves)
    if (workspace.layout().win ("mix").open && live.isPlaying() && js::get (state.project(), "autos").size() > 0)
        mixerView.repaint (0, 0, mixerView.getWidth(), ui::MixerView::stripH + 10);
}

void MainComponent::paint (juce::Graphics& g)
{
    ui::FrameStats::begin ("frame");
    if (ui::FrameStats::on)
        ui::FrameStats::area = g.getClipBounds();
    g.fillAll (bg0);
    if (! audioStarted)
    {
        if (app::startupMarks().empty() || app::startupMarks().back().first != "first paint")
            app::startupMark ("first paint");
        juce::Component::SafePointer<MainComponent> self (this);
        juce::MessageManager::callAsync ([self] { if (self != nullptr) self->startAudio(); });
    }
}

void MainComponent::startAudio()
{
    if (audioStarted)
        return;
    audioStarted = true;
    app::startupMark ("before audio");
    initialiseAudio();
    app::startupMark ("audio");
    applyAhead();
}

void MainComponent::loadMidiMaps()
{
    midiMaps = midi::fromVar (settings.get ("midiMaps"));
    std::vector<std::pair<juce::String, int>> notes;
    for (auto& m : midiMaps)
        if (m.note)
            notes.push_back ({ m.device, m.number });
    liveMidi.setMappedNotes (notes);
    std::vector<ui::MidiPanel::MappingRow> rows;
    for (auto& m : midiMaps)
        rows.push_back ({ midi::label (state.project(), m.target) + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x90 ")) + midi::sourceText (m), m.mode, midi::isButton (m.target) });
    midiPanel.setMappings (rows);
}

void MainComponent::saveMidiMaps()
{
    settings.set ("midiMaps", midi::toVar (midiMaps));
    loadMidiMaps();
}

void MainComponent::midiLearnMenu (const juce::String& target)
{
    // right-click a control: MIDI learn, or Forget MIDI when it has a mapping
    juce::PopupMenu m;
    const auto name = midi::label (state.project(), target);
    m.addSectionHeader (name);
    m.addItem ("MIDI learn", [this, target, name]
    {
        learnTarget = target;
        liveMidi.setLearning (true);
        toast.show ("MIDI learn: move a knob or press a button on your controller for " + name + " (Escape cancels)");
    });
    juce::StringArray sources;
    for (auto& x : midiMaps)
        if (x.target == target)
            sources.add (midi::sourceText (x));
    if (! sources.isEmpty())
        m.addItem ("Forget MIDI (" + sources.joinIntoString (", ") + ")", [this, target, name]
        {
            midiMaps.erase (std::remove_if (midiMaps.begin(), midiMaps.end(), [&target] (const midi::Mapping& x) { return x.target == target; }), midiMaps.end());
            saveMidiMaps();
            toast.show (name + ": MIDI mapping removed");
        });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void MainComponent::LearnClicks::mouseDown (const juce::MouseEvent& e)
{
    // a right-click on a control that carries a MIDI target (or inside one)
    if (! e.mods.isPopupMenu())
        return;
    for (auto* c = e.originalComponent; c != nullptr; c = c->getParentComponent())
        if (const auto t = c->getProperties()["midiTarget"].toString(); t.isNotEmpty())
        {
            juce::Component::SafePointer<MainComponent> self (&owner);
            juce::MessageManager::callAsync ([self, t] { if (self != nullptr) self->midiLearnMenu (t); });
            return;
        }
}

void MainComponent::handleControls (const std::vector<midi::LiveMidiInput::Control>& ctrls)
{
    auto& S = state.project();
    bool dirty = false;
    for (auto& c : ctrls)
    {
        if (learnTarget.isNotEmpty())
        {
            if (c.note && c.value == 0)
                continue; // a key let go: learn from the press
            midi::Mapping m;
            m.device = c.deviceName;
            m.channel = c.channel;
            m.note = c.note;
            m.number = c.number;
            m.target = learnTarget;
            m.mode = midi::isButton (learnTarget) ? juce::String ("toggle") : c.note ? juce::String ("momentary") : juce::String ("abs");
            // one control drives one thing: an older mapping of the same control goes
            midiMaps.erase (std::remove_if (midiMaps.begin(), midiMaps.end(), [&m] (const midi::Mapping& x)
                                            { return x.device == m.device && x.note == m.note && x.number == m.number && (x.channel == 0 || x.channel == m.channel); }),
                            midiMaps.end());
            midiMaps.push_back (m);
            toast.show ("MIDI learn: " + midi::sourceText (m) + " now drives " + midi::label (S, learnTarget));
            learnTarget.clear();
            liveMidi.setLearning (false);
            saveMidiMaps();
            continue;
        }
        bool mapped = false;
        for (auto& m : midiMaps)
        {
            if (m.note != c.note || m.number != c.number || (m.channel != 0 && m.channel != c.channel) || (m.device.isNotEmpty() && m.device != c.deviceName))
                continue;
            mapped = true;
            if (m.target.startsWith ("plug:"))
            {
                // a plug-in parameter: the knob drives it directly (it is part of the plug-in's state)
                const auto parts = juce::StringArray::fromTokens (m.target, ":", "");
                auto* p = pluginFor (parts[1], parts[2]);
                const int k = parts[3].getIntValue();
                if (p != nullptr && k >= 0 && k < p->getParameters().size())
                {
                    auto* q = p->getParameters()[k];
                    if (const auto nv = midi::move (m, q->getValue(), c.value))
                        q->setValueNotifyingHost (static_cast<float> (*nv));
                }
                continue;
            }
            const double v = c.note ? (c.value > 0 ? 1.0 : 0.0) : c.value / 127.0;
            const bool pressed = v >= .5 && m.last < .5, released = v < .5 && m.last >= .5;
            if (midi::isButton (m.target) || m.mode == "toggle" || m.mode == "momentary")
            {
                const double was = m.last;
                m.last = v;
                juce::ignoreUnused (was);
                if (midi::isTransport (m.target))
                {
                    if (! pressed)
                        continue;
                    if (m.target == "play")
                        togglePlay();
                    else if (m.target == "stop")
                    {
                        if (live.isPlaying())
                            togglePlay();
                    }
                    else
                        toggleRecord();
                    continue;
                }
                const auto cur = midi::get (S, m.target);
                if (! cur)
                    continue;
                double nv = *cur;
                if (m.mode == "momentary")
                {
                    if (! pressed && ! released)
                        continue;
                    nv = pressed ? 1.0 : 0.0;
                }
                else
                {
                    if (! pressed)
                        continue;
                    nv = *cur >= .5 ? 0.0 : 1.0;
                }
                state.commit();
                midi::set (S, m.target, nv);
                dirty = true;
                continue;
            }
            // a knob or fader: soft takeover, or steps for an endless encoder
            const auto cur = midi::get (S, m.target);
            if (! cur)
                continue;
            if (const auto nv = midi::move (m, *cur, c.value))
            {
                const double now = juce::Time::getMillisecondCounterHiRes();
                if (now - lastMidiMove > 600)
                    state.commit(); // a burst of moves is one undo step
                lastMidiMove = now;
                midi::set (S, m.target, *nv);
                dirty = true;
            }
        }
        // the mod wheel (CC 1), unless a mapping has it: the Tone of the channels this keyboard plays
        if (! mapped && ! c.note && c.number == 1)
        {
            const auto targets = liveMidi.targetsOf (c.deviceId, c.deviceName, c.channel);
            bool any = false;
            for (auto& id : targets)
                if (auto ch = model::chan (S, id); js::truthy (ch) && js::get (ch, "type").toString() != "vocal")
                {
                    if (! any)
                    {
                        const double now = juce::Time::getMillisecondCounterHiRes();
                        if (now - lastMidiMove > 600)
                            state.commit(); // a sweep of the wheel is one undo step
                        lastMidiMove = now;
                        any = true;
                    }
                    js::set (model::mixOf (state.project(), model::stripIn (state.project(), js::get (ch, "id").toString())), "tone", std::round (c.value / 127.0 * 100) / 100);
                }
            dirty = dirty || any;
        }
    }
    if (dirty)
        state.changed();
}

void MainComponent::wireAssistant()
{
    juce::Desktop::getInstance().addGlobalMouseListener (&learnClicks);
    midiPanel.onForgetMapping = [this] (int i)
    {
        if (i >= 0 && i < static_cast<int> (midiMaps.size()))
        {
            midiMaps.erase (midiMaps.begin() + i);
            saveMidiMaps();
        }
    };
    midiPanel.onMappingMode = [this] (int i, const juce::String& mode)
    {
        if (i >= 0 && i < static_cast<int> (midiMaps.size()))
        {
            midiMaps[static_cast<size_t> (i)].mode = mode;
            saveMidiMaps();
        }
    };
    loadMidiMaps();
    // the dock: who answers, what it knows of the app, and what its actions do here
    assistant.makeProvider = [this] { return ui::providerFromSettings (settings); };
    assistant.providerName = [this] { return ui::providerNameFromSettings (settings); };
    assistant.setting = [this] (const juce::String& k) { return settings.get (k); };
    assistant.setSetting = [this] (const juce::String& k, const juce::var& v) { settings.set (k, v); };
    assistant.toast = [this] (const juce::String& m) { toast.show (m); };
    assistant.onSettings = [this] { settingsPanel.showSection ("asst"); settingsPanel.setVisible (true); settingsPanel.toFront (true); };
    assistant.startTour = [this] (const juce::Array<juce::var>& steps) { tour.start (steps); };
    assistant.uiInfo = [this]
    {
        assistant::UiInfo u;
        for (auto w : { "list", "rack", "roll", "mix", "voc", "sc", "smp", "graph" })
            if (workspace.layout().win (w).open)
                u.openWindows.add (w);
        u.frontWindow = u.openWindows.contains (workspace.layout().front()) ? workspace.layout().front() : u.openWindows.isEmpty() ? juce::String() : u.openWindows[u.openWindows.size() - 1];
        if (u.openWindows.contains ("graph"))
            u.graph = graphView.sheet().toVar();
        u.library = &library;
        u.metronome = static_cast<bool> (settings.get ("metro"));
        return u;
    };
    assistant.openVocal = [this] (const juce::String& id)
    {
        if (! workspace.layout().win ("voc").open)
            workspace.toggle ("voc");
        vocalView.refresh();
        juce::ignoreUnused (id);
    };
    assistant.openSampler = [this] (const juce::String& id)
    {
        if (! workspace.layout().win ("smp").open)
            workspace.toggle ("smp");
        samplerView.showChannel (id);
    };
    auto& h = assistant.hooks;
    h.newVocal = [this] (juce::var& c)
    {
        model::newVocalDefaults (c, settings.get ("newVocPreset").toString(), static_cast<bool> (settings.get ("newVocClean")), settings.get ("vocPresets"));
    };
    h.library = &library;
    h.openWindow = [this] (const juce::String& w) { if (! workspace.layout().win (w).open) workspace.toggle (w); };
    h.showBrowser = [this] { if (! showBrowser) setSidePanels (true, showAssistant); };
    h.openExport = [this] { showExportMenu(); };
    h.play = [this] { if (! live.isPlaying()) togglePlay(); };
    h.stop = [this] { if (live.isPlaying()) togglePlay(); };
    h.undo = [this] (bool redo)
    {
        juce::Component::SafePointer<MainComponent> self (this);
        juce::MessageManager::callAsync ([self, redo] { if (self != nullptr) self->undo (redo); });
    };
    h.toast = [this] (const juce::String& m) { toast.show (m); };
    h.setMetronome = [this] (bool on) { settings.set ("metro", on); };
    h.runAutopilot = [this] (bool) { runAutopilot(); };
    h.followSong = [this]
    {
        auto copy = js::deepCopy (state.project());
        bool ok = false;
        const auto msg = sidechain::songDepth (copy, ok);
        if (ok)
            state.restore (model::projectToJson (copy));
        return std::pair { ok, msg };
    };
    h.bounceInto = [this] (const juce::String& chId, const juce::String& type)
    {
        const auto* s = model::SoundCatalog::builtIn().find (type);
        const auto r = bounceSound (type, .6, {});
        auto ch = model::chan (state.project(), chId);
        if (! r || ! js::truthy (ch) || s == nullptr)
            return;
        state.commit();
        sampler::setSample (ch, r->first, s->name, true, r->second, true, static_cast<double> (js::get (state.project(), "bpm")));
        state.changed();
    };
    h.detectKey = [this] (const juce::var& ch) -> std::optional<std::pair<int, bool>>
    {
        // vocals.js vocDetectKey: from the notes this track's takes spend their time on
        std::vector<std::pair<std::vector<float>, std::vector<float>>> ans;
        if (auto* tk = js::get (state.project(), "takes").getArray())
            for (auto& t : *tk)
                if (js::get (t, "ch").toString() == js::get (ch, "id").toString())
                    if (const auto i = vocals::VocalProcessor::shared().info (js::get (t, "id").toString()))
                        ans.emplace_back (i->pitch.f0, i->pitch.conf);
        if (ans.empty())
            return std::nullopt;
        std::optional<dsp::vdsp::Key> prefer;
        const auto sc = js::get (state.project(), "scale").toString();
        if (sc == "major" || sc == "minor")
            prefer = dsp::vdsp::Key { static_cast<int> (js::toNumber (js::get (state.project(), "key"))) % 12, sc == "minor", 0 };
        const auto r = dsp::vdsp::detectKey (ans, prefer);
        return r ? std::optional<std::pair<int, bool>> ({ r->key, r->minor }) : std::nullopt;
    };
    if (auto* a = settings.get ("ascPresets").getArray())
        h.userAscPresets = *a;
    settingsPanel.onAssistantChange = [this] { assistant.refreshMode(); };
    offlineAi->onInstalled = [this]
    {
        assistant.refreshMode();
        assistant.toast ("The offline AI is ready. Ask it anything.");
    };
    assistant.refreshMode();

    // the tutorial: what its card sees and does
    h.plugins = [this] (const juce::String& set, const juce::String& search) { freePlugins (set, search); };
    h.lesson = [this] (const juce::String& genre) { lesson (genre); };
    h.finish = [this] (const juce::var& a)
    {
        if (js::truthy (js::get (a, "off")))
        {
            js::set (state.project(), "finish", juce::var());
            return;
        }
        ui::FinishAsk k;
        k.start = ! js::truthy (js::get (a, "open"));
        const auto flag = [&a] (const char* n) { const auto v = js::get (a, n); return js::isNullish (v) || js::truthy (v); };
        k.balance = flag ("balance");
        k.master = flag ("master");
        const auto l = js::get (a, "loud").toString();
        k.lufs = l == "streaming" ? -14 : l == "very" ? -7.5 : -9;
        k.likeHeard = js::get (a, "like").toString().isNotEmpty();
        // (after the reply's other changes are in)
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<MainComponent> (this), k] { if (self != nullptr) self->finishSong (k); });
    };
    h.graph = [this] (const juce::var& a)
    {
        // (after the reply's other changes are in)
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<MainComponent> (this), a]
        {
            if (self == nullptr)
                return;
            self->workspace.show ("graph");
            auto& view = self->graphView;
            if (js::truthy (js::get (a, "clear")))
                return view.clear();
            if (const auto example = js::get (a, "example").toString(); example.isNotEmpty())
                view.open (example);
            else if (const auto style = js::get (a, "beat").toString(); style.isNotEmpty()) // (an AI named a style: the app writes it)
            {
                juce::Random rnd;
                for (auto& made : assistant::graphBeat (style, self->state.project(), rnd).actions)
                    if (js::get (made, "do").toString() == "graph")
                        view.put (graph::Sheet::from (made));
            }
            else if (const auto s = graph::changed (view.sheet(), a); ! s.lines.empty())
            {
                // (and what is new is what you see)
                const auto before = view.sheet().toVar();
                view.put (s);
                const auto after = view.sheet().toVar();
                for (int i = 0; i < js::get (after, "lines").size(); ++i)
                    if (i >= js::get (before, "lines").size() || js::toJson (js::get (after, "lines")[i]) != js::toJson (js::get (before, "lines")[i]))
                    {
                        view.select (i);
                        break;
                    }
            }
            // (an AI can write one that doesn't read)
            const graph::Score read (view.sheet(), assistant::tuneOf (self->state.project()));
            for (int i = 0; i < static_cast<int> (view.sheet().lines.size()); ++i)
                if (const auto p = read.problem (i); p.isNotEmpty())
                {
                    self->toast.show ("Line " + juce::String (i + 1) + " can't be read yet: " + p);
                    break;
                }
            if (js::truthy (js::get (a, "play")))
                self->graphView.play();
        });
    };
    h.aiVocal = [this] (const juce::var& a)
    {
        ui::AiVocalAsk k;
        k.text = js::get (a, "text").toString().trim();
        k.start = k.text.isNotEmpty();
        k.use = js::truthy (js::get (a, "add"));
        const auto pick = [] (const auto& list, const juce::String& id)
        {
            for (size_t i = 0; i < list.size(); ++i)
                if (id.equalsIgnoreCase (list[i].id))
                    return static_cast<int> (i);
            return -1;
        };
        if (const auto v = js::get (a, "voice").toString(); v.isNotEmpty())
            if (k.singer = pick (voice::singers(), v); k.singer < 0)
                k.singer = voice::singerFor (v);
        // (not named: performed to the song, without an effect, rather than whatever the last one was)
        if (k.start)
            if (k.way = pick (voice::ways(), js::get (a, "style").toString()); k.way < 0)
                k.way = static_cast<int> (voice::Way::song);
        k.effect = k.start ? std::max (0, pick (voice::effects(), js::get (a, "effect").toString())) : -1;
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<MainComponent> (this), k] { if (self != nullptr) self->aiVocal (k); });
    };
    h.hear = [this] (const juce::String& what)
    {
        if (what == "file")
            assistant.pickSong();
        else if (what == "stop")
            assistant.stopListening();
        else
            assistant.listen();
    };
    assistant.pickSong = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Pick a song to learn from", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.mp3;*.m4a;*.mp4;*.wav;*.flac;*.ogg;*.aif;*.aiff;*.wma");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile())
                assistant.hear (fc.getResult());
        });
    };
    h.battle = [this] (const juce::String& what)
    {
        if (what == "finish" && battle.isOn())
            finishBattle();
        else if (what == "finish")
            toast.show ("No battle is on");
        else if (what == "import")
            chooseKit();
        else if (what == "add" && ! battle.sounds().allItems().empty())
        {
            juce::StringArray ids;
            for (auto& it : battle.sounds().allItems())
                ids.add (it.id);
            addBattleSounds (ids);
        }
        else if (what == "add")
            toast.show (battle.isOn() ? "The battle's kit isn't here yet" : "No battle is on");
        else
            startBattle (true);
    };
    lessonPanel.root = [this]() -> juce::Component& { return *this; };
    lessonPanel.ui = [this]
    {
        assistant::LessonUi u;
        for (auto w : { "list", "rack", "roll", "mix", "voc", "sc", "smp", "graph" })
            if (workspace.layout().win (w).open && ! workspace.layout().buried (w))
                u.open.insert (w);
        if (showBrowser)
            u.open.insert ("browser");
        u.playing = live.isPlaying();
        return u;
    };
    lessonPanel.runExample = [this] (const juce::Array<juce::var>& acts)
    {
        const auto r = assistant::run (state, acts, assistant.hooks);
        if (! r.errors.isEmpty())
            toast.show (r.errors[0]);
        else if (! r.done.isEmpty())
            toast.show (r.done.joinIntoString (". "), [this] { undo (false); });
    };
    lessonPanel.home = [this]
    {
        // under the dock's title, above the box to type in (and a few lines of the conversation)
        return showAssistant ? assistant.getBounds().withTrimmedTop (56).withTrimmedBottom (190).reduced (6, 0) : juce::Rectangle<int>();
    };
    lessonPanel.onHome = [this] (int height) { assistant.setTopSpace (height); };
    lessonPanel.onPlace = [this] (const juce::String& genre, int step) { settings.set ("lesson", genre.isEmpty() ? juce::String() : genre + ":" + juce::String (step)); };

    // guided tours: open what the target is in, then point at it (or at its window)
    tour.root = [this]() -> juce::Component& { return *this; };
    tour.prepare = [this] (const juce::String& t)
    {
        if (const auto w = ui::windowOfGuide (t); w.isNotEmpty() && (! workspace.layout().win (w).open || workspace.layout().front() != w))
        {
            workspace.show (w); // (open but behind another window: to the front, or the outline points at what covers it)
            if (workspace.layout().buried (w))
                toast.show ("The " + ui::WindowLayout::title (w) + " window is under one that stays on top: right-click that one's button up top to unpin it");
        }
        if (t.startsWith ("browser") && ! showBrowser)
            setSidePanels (true, showAssistant);
        if (t.startsWith ("voc-"))
            vocalView.showTabFor (t);
        if (t == "settings" || t == "project" || t == "export")
            return;
    };
    tour.fallback = [this] (const juce::String& t) -> juce::Component*
    {
        const auto w = ui::windowOfGuide (t);
        return w.isNotEmpty() && workspace.layout().win (w).open ? &workspace.window (w) : nullptr;
    };
    // the guide ids the web app's tours and the assistant use
    toolbar.tagGuides();
    ui::guide (browser, "browser-search browser-sounds browser-patterns browser-grooves browser-my browser-battle");
    ui::guide (assistant, "assist");
    ui::guide (rack, "rack-steps rack-pattern rack-new rack-clone rack-length rack-swing rack-add rack-midi rack-groove rack-inspector");
    ui::guide (roll, "roll-key roll-glide roll-grid roll-channel roll-snap roll-scale roll-tools roll-fx roll-velocity roll-pitch roll-zoom roll-nav");
    ui::guide (mixerView, "mix-strips mix-fx mix-sidechain mix-clipper mix-autosc");
    ui::guide (sidechainView, "sc-curve sc-trigger sc-targets sc-band sc-preview");
}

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
    soundPicker.setBounds (getLocalBounds());
    tour.setBounds (getLocalBounds());
    lessonPanel.setBounds (getLocalBounds());
    midiDialog.setBounds (getLocalBounds());
    midiPanel.setBounds (getLocalBounds());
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
    if (! persist)
        return; // the self-tests leave your layout alone
    auto* o = new juce::DynamicObject();
    o->setProperty ("browser", showBrowser);
    o->setProperty ("assistant", showAssistant);
    juce::Array<juce::var> cats;
    for (auto& c : browser.openCategories())
        cats.add (c);
    o->setProperty ("openCategories", cats);
    const auto nature = browser.soundNature();
    o->setProperty ("sounds", nature == model::SoundNature::synthetic ? "synthetic" : nature == model::SoundNature::organic ? "organic" : "all");
    platform::saveLater (platform::getAppDataFile ("ui.json"), juce::JSON::toString (juce::var (o)));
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
    auto x = engine::renderOne (id, o);
    while (x.size() > 1 && std::abs (x.back()) < 1e-4f)
        x.pop_back(); // (it has stopped when it can't be heard any more)
    auto clip = std::make_shared<AudioEngine::Clip>();
    clip->left.resize (x.size());
    for (size_t i = 0; i < x.size(); ++i)
        clip->left[i] = x[i] * 0.64f; // the preview strip's level (A.preview: out .64)
    clip->right = clip->left;
    previewClip = clip.get();
    engine.playClip (std::move (clip));
}

void MainComponent::stopPreview()
{
    if (engine.isClipPlaying (previewClip))
        engine.fadeClip();
    previewClip = nullptr;
}

void MainComponent::previewSample (const juce::String& sid)
{
    // A.previewSample: the sound as it is (up to 30 s), at the preview strip's level
    auto ch = model::mkSampler (sid, "Preview");
    sampler::NoteOptions o;
    o.max = 30;
    auto [l, r] = sampler::renderNote (ch, std::nullopt, 30, .9, engine.getSampleRate(), static_cast<double> (js::get (state.project(), "bpm")), o);
    if (l.empty())
    {
        toast.show ("That sound is missing from this computer");
        return;
    }
    auto clip = std::make_shared<AudioEngine::Clip>();
    clip->left = std::move (l);
    clip->right = std::move (r);
    for (auto* x : { &clip->left, &clip->right })
        for (auto& v : *x)
            v *= .8f;
    previewClip = clip.get();
    engine.playClip (std::move (clip));
}

void MainComponent::auditionSampler (const juce::var& ch, std::optional<double> pitch)
{
    // A.audition for a sampler: a short note, at most 3 s, cutting the last one
    sampler::NoteOptions o;
    o.max = 3;
    o.solo = true;
    auto [l, r] = sampler::renderNote (ch, pitch, .3, .85, engine.getSampleRate(), static_cast<double> (js::get (state.project(), "bpm")), o);
    if (l.empty())
        return;
    auto clip = std::make_shared<AudioEngine::Clip>();
    const float vol = static_cast<float> (js::toNumber (ch, "vol"));
    clip->left = std::move (l);
    clip->right = std::move (r);
    for (auto* x : { &clip->left, &clip->right })
        for (auto& v : *x)
            v *= vol;
    engine.playClip (std::move (clip));
}

namespace
{
juce::var newSampler (const juce::var& S, const juce::String& sid, const juce::String& name)
{
    int n = 0;
    for (auto& c : *js::get (S, "channels").getArray())
        n += js::get (c, "type").toString() == "sampler" ? 1 : 0;
    auto c = model::mkSampler (sid.isNotEmpty() ? juce::var (sid) : juce::var(), sid.isNotEmpty() ? name : (n > 0 ? "Sampler " + juce::String (n + 1) : juce::String ("Sampler")));
    if (sid.isNotEmpty())
    {
        static const char* cols[] = { "#f2b84b", "#f08a5d", "#e7cf73", "#9fd36b", "#6fc7d9", "#8fa2ff", "#c58df0", "#f28fb7" };
        uint32_t h = 0;
        for (auto p = name.getCharPointer(); ! p.isEmpty(); ++p)
            h = h * 31 + static_cast<uint32_t> (*p);
        js::set (c, "color", cols[h % 8]);
    }
    return c;
}
} // namespace

void MainComponent::addSampler (const juce::String& sid, const juce::String& name, std::optional<int> root, bool quiet)
{
    // B.addSampler
    juce::String id;
    edit ([&] (juce::var& S)
    {
        auto c = newSampler (S, sid, name);
        if (root)
            js::set (js::get (c, "smp"), "root", *root);
        js::get (S, "channels").getArray()->add (c);
        id = js::get (c, "id").toString();
        js::set (S, "sel", id);
    });
    if (! workspace.layout().win ("rack").open)
        workspace.toggle ("rack");
    const auto c = model::chan (state.project(), id);
    if (sid.isNotEmpty() && ! root)
        autoRoot (id);
    if (sid.isNotEmpty() && ! live.isPlaying() && static_cast<bool> (settings.get ("audition")))
        auditionSampler (c);
    if (! quiet)
        toast.show (js::get (c, "name").toString() + (sid.isNotEmpty() ? " added as a sampler channel" : " added"), [this] { undo (false); });
}

void MainComponent::autoRoot (const juce::String& chId)
{
    // (an AI vocal's is known)
    if (auto known = js::get (model::chan (state.project(), chId), "smp"); js::truthy (known))
        if (const auto* it = library.bySid (js::get (known, "sid").toString()); it != nullptr && it->root >= 0)
        {
            js::set (known, "root", it->root);
            js::set (known, "fine", 0);
            state.changed();
            return;
        }
    if (! static_cast<bool> (settings.get ("smpRoot")))
        return;
    const auto smp = js::get (model::chan (state.project(), chId), "smp");
    const auto sid = js::get (smp, "sid").toString();
    if (sid.isEmpty())
        return;
    const double s0 = js::isNullish (js::get (smp, "s")) ? 0 : js::toNumber (js::get (smp, "s"));
    const double e0 = js::isNullish (js::get (smp, "e")) ? 1 : js::toNumber (js::get (smp, "e"));
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, chId, sid, s0, e0]
    {
        const auto v = sampler::SampleStore::shared().find (sid);
        const auto r = v != nullptr ? sampler::detectRoot (*v, s0, e0) : std::nullopt;
        if (! r || r->conf <= .3)
            return;
        juce::MessageManager::callAsync ([self, chId, sid, r]
        {
            if (self == nullptr)
                return;
            // still the same channel with the same sound: part of adding it (no undo step of its own)
            auto smp2 = js::get (model::chan (self->state.project(), chId), "smp");
            if (js::get (smp2, "sid").toString() != sid)
                return;
            js::set (smp2, "root", r->root);
            js::set (smp2, "fine", r->fine);
            self->state.changed();
        });
    });
}

void MainComponent::useLibItem (const juce::String& itemId, const juce::String& chId)
{
    const auto* it = libItem (itemId);
    if (it == nullptr)
        return;
    auto ch = model::chan (state.project(), chId);
    if (! js::truthy (ch))
    {
        addSampler (it->sid, it->name);
        return;
    }
    if (js::get (ch, "type").toString() == "vocal")
    {
        toast.show ("Vocal tracks play takes. Drop the sound on the channel rack instead.");
        return;
    }
    state.commit();
    const auto was = js::get (ch, "type").toString(), before = js::get (ch, "name").toString();
    sampler::setSample (ch, it->sid, it->name, was == "sampler", {}, true, static_cast<double> (js::get (state.project(), "bpm")));
    model::renameToSound (ch, it->name);
    state.changed();
    autoRoot (chId);
    if (! live.isPlaying() && static_cast<bool> (settings.get ("audition")))
        auditionSampler (model::chan (state.project(), chId));
    const auto now = js::get (ch, "name").toString();
    toast.show (was == "sampler" ? (before == now && before != it->name ? now + " now plays " + it->name : it->name + " loaded")
                                 : now + " is now a sampler playing " + it->name + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "its notes and mix stay",
                [this] { undo (false); });
}

void MainComponent::dropLibItems (const juce::StringArray& ids, const juce::String& chId)
{
    // rack.js drop: onto a channel (the first; any more as new samplers), or each as a new sampler
    std::vector<const model::SoundLibrary::Item*> its;
    for (auto& id : ids)
        if (const auto* it = libItem (id))
            its.push_back (it);
    if (its.empty())
        return;
    if (chId.isNotEmpty())
    {
        useLibItem (its[0]->id, chId);
        for (size_t i = 1; i < its.size(); ++i)
            addSampler (its[i]->sid, its[i]->name, {}, true);
    }
    else
        for (size_t i = 0; i < its.size(); ++i)
            addSampler (its[i]->sid, its[i]->name, {}, i + 1 < its.size());
}

void MainComponent::bounceSoundInto (const juce::String& soundId, const juce::String& chId)
{
    // sampler.js bounceInto: one of Beatbench's own sounds, rendered into this sampler (or a new one)
    const auto* S = model::SoundCatalog::builtIn().find (soundId);
    if (S == nullptr)
        return;
    const auto r = bounceSound (soundId, .6, {});
    if (! r)
        return;
    auto ch = model::chan (state.project(), chId);
    if (js::truthy (ch) && js::get (ch, "type").toString() != "vocal")
    {
        state.commit();
        sampler::setSample (ch, r->first, S->name, true, r->second, true, static_cast<double> (js::get (state.project(), "bpm")));
        state.changed();
    }
    else
        addSampler (r->first, S->name, r->second, true);
    toast.show (S->name + " sampled" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "it's in My sounds, Sampled from Beatbench", [this] { undo (false); });
}

std::optional<std::pair<juce::String, int>> MainComponent::bounceSound (const juce::String& type, double tone, const juce::String& name)
{
    // samples.js bounceSound: the sound at its root, held a while for synths, trimmed and faded
    const auto* S = model::SoundCatalog::builtIn().find (type);
    if (S == nullptr)
        return std::nullopt;
    const bool synth = S->kind == "synth";
    const double a = js::toNumber (js::get (S->params, "a"));
    const double hold = synth ? std::min (2.4, std::max (.9, (std::isfinite (a) ? a : 0.0) + .8)) : .5, sec = synth ? hold + 2.6 : 2.5;
    constexpr double sr = 44100;
    engine::RenderOneOptions o;
    o.pitch = S->root;
    o.duration = hold;
    o.seconds = sec;
    o.sampleRate = sr;
    o.step = ! synth;
    o.tone = tone;
    auto y = engine::renderOne (type, o);
    float pk = 0;
    for (auto v : y)
        pk = std::max (pk, std::abs (v));
    long end = static_cast<long> (y.size()) - 1;
    const float th = pk * std::pow (10.0f, -3.0f);
    while (end > sr * .05 && std::abs (y[static_cast<size_t> (end)]) < th)
        --end;
    end = std::min (static_cast<long> (y.size()), end + static_cast<long> (std::lround (sr * .01)));
    y.resize (static_cast<size_t> (end));
    const auto f = std::min (y.size(), static_cast<size_t> (std::lround (sr * .006)));
    for (size_t i = 0; i < f; ++i)
        y[y.size() - 1 - i] *= static_cast<float> (i) / static_cast<float> (f);
    const auto nm = name.isNotEmpty() ? name : S->name;
    const auto sid = sampler::SampleStore::shared().store ({ y }, sr, nm);
    juce::String folder;
    for (auto& fo : library.allFolders())
        if (fo.parent.isEmpty() && fo.name == "Sampled from Beatbench")
            folder = fo.id;
    if (folder.isEmpty())
        folder = library.newFolder ({}, "Sampled from Beatbench");
    library.addItem (sid, nm, folder, y.size() / sr, 1);
    return std::make_pair (sid, S->root);
}

void MainComponent::bounceInto (const juce::String& chId)
{
    // a menu of Beatbench's sounds; the one picked is sampled onto the channel
    juce::PopupMenu m;
    ui::addSoundMenus (m, {}, [this, chId] (const model::SoundInfo& s)
    {
        const auto name = s.name;
        const auto r = bounceSound (s.id, .6, {});
        if (! r)
            return;
        auto ch = model::chan (state.project(), chId);
        if (! js::truthy (ch))
            return;
        state.commit();
        sampler::setSample (ch, r->first, name, true, r->second, true, static_cast<double> (js::get (state.project(), "bpm")));
        state.changed();
        toast.show (name + " sampled into " + js::get (ch, "name").toString() + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "it's in My sounds, Sampled from Beatbench",
                    [this] { undo (false); });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void MainComponent::sampleChannel (const juce::String& chId)
{
    // B.sampleChannel: the channel becomes a sampler playing its own sound; its notes and mix stay
    auto ch = model::chan (state.project(), chId);
    if (! js::truthy (ch))
        return;
    const auto type = js::get (ch, "type").toString();
    const auto* S = model::SoundCatalog::builtIn().find (type);
    if (S == nullptr || type == "sampler" || type == "vocal")
        return;
    const auto r = bounceSound (type, js::toNumber (ch, "tone"), S->name + " (sampled)");
    if (! r)
        return;
    state.commit();
    const auto tune = js::get (ch, "tune"), name = js::get (ch, "name");
    sampler::setSample (ch, r->first, S->name + " (sampled)", false, r->second, false);
    js::set (ch, "name", name);
    js::set (ch, "tune", tune);
    js::set (ch, "tone", .6);
    state.changed();
    toast.show (js::get (ch, "name").toString() + " is a sampler now" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "its sound is in My sounds, Sampled from Beatbench",
                [this] { undo (false); });
}

void MainComponent::importFiles (const juce::Array<juce::File>& files, const juce::String& folder, bool addChannels, const juce::String& intoChannel)
{
    // B.importSamples: decoded and stored off the message thread, then put in My sounds
    juce::Array<juce::File> audio;
    for (auto& f : files)
        if (io::isAudioFile (f))
            audio.add (f);
    if (audio.isEmpty())
    {
        toast.show ("Those aren't audio files. Try WAV, MP3, OGG, FLAC or M4A.");
        return;
    }
    if (audio.size() > 1)
        toast.show ("Importing " + juce::String (audio.size()) + " sounds...");
    const double maxSeconds = static_cast<double> (settings.get ("smpMax"));
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, audio, folder, addChannels, maxSeconds, intoChannel]
    {
        struct Done { juce::String sid, name; double dur; int chs; };
        std::vector<Done> done;
        juce::StringArray bad, longOnes;
        for (auto& f : audio)
        {
            io::DecodedAudio d;
            if (const auto r = io::decodeAudioFile (f, d, maxSeconds); r.failed())
            {
                (r.getErrorMessage().contains ("limit") ? longOnes : bad).add (f.getFileName());
                continue;
            }
            const auto name = io::soundNameFor (f);
            const auto sid = sampler::SampleStore::shared().store (d.channels, d.sampleRate, name);
            done.push_back ({ sid, name, d.seconds(), static_cast<int> (std::min<size_t> (2, d.channels.size())) });
        }
        juce::MessageManager::callAsync ([self, done, bad, longOnes, folder, addChannels, maxSeconds, intoChannel]
        {
            if (self == nullptr)
                return;
            auto f = self->library.folder (folder) != nullptr ? folder : juce::String();
            for (auto& d : done)
                self->library.addItem (d.sid, d.name, f, d.dur, d.chs);
            if (addChannels && intoChannel.isNotEmpty() && ! done.empty() && js::truthy (model::chan (self->state.project(), intoChannel)))
            {
                // the sampler window's Load file: the first onto its channel, any more as new samplers
                auto ch = model::chan (self->state.project(), intoChannel);
                self->state.commit();
                sampler::setSample (ch, done[0].sid, done[0].name, js::get (ch, "type").toString() == "sampler", {}, true,
                                    static_cast<double> (js::get (self->state.project(), "bpm")));
                self->state.changed();
                for (size_t i = 1; i < done.size(); ++i)
                    self->addSampler (done[i].sid, done[i].name);
                self->toast.show (done.size() == 1 ? done[0].name + " loaded" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "it's in My sounds too"
                                                   : juce::String (done.size()) + " sounds loaded" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "they're in My sounds too",
                                  [self] { if (self != nullptr) self->undo (false); });
                return;
            }
            if (addChannels)
                for (auto& d : done)
                    self->addSampler (d.sid, d.name);
            const auto where = f.isNotEmpty() ? self->library.path (f) : juce::String ("My sounds");
            juce::String msg = done.empty() ? juce::String ("Nothing imported")
                                            : (done.size() == 1 ? done[0].name : juce::String (done.size()) + " sounds") + " added to " + where;
            if (! bad.isEmpty())
                msg << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) << "couldn't read " << (bad.size() == 1 ? bad[0] : juce::String (bad.size()) + " files");
            if (! longOnes.isEmpty())
                msg << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) << (longOnes.size() == 1 ? longOnes[0] : juce::String (longOnes.size()) + " files") << " longer than "
                    << juce::roundToInt (maxSeconds / 60) << " min (see Settings, Samples)";
            if (! addChannels || done.empty())
                self->toast.show (msg);
        });
    });
}

void MainComponent::chooseImport (const juce::String& folder)
{
    chooser = std::make_unique<juce::FileChooser> ("Import sounds into My sounds", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.mp3;*.m4a;*.mp4;*.aac;*.ogg;*.oga;*.opus;*.flac;*.aif;*.aiff;*.caf;*.wma;*.webm");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this, folder] (const juce::FileChooser& fc)
    {
        if (! fc.getResults().isEmpty())
            importFiles (fc.getResults(), folder, false);
    });
}

const model::SoundLibrary::Item* MainComponent::libItem (const juce::String& id) const
{
    const auto* it = library.item (id);
    return it != nullptr ? it : battle.sounds().item (id);
}

void MainComponent::startBattle (bool openSite)
{
    const bool was = battle.isOn();
    battle.start();
    battle.sounds().setOpen ({}, true);
    if (! showBrowser)
        setSidePanels (true, showAssistant);
    browser.refresh();
    if (openSite)
        juce::URL (io::battleSite).launchInDefaultBrowser();
    if (! was)
        toast.show ("Battle on: press Download ZIP on the site and the kit comes in by itself");
}

void MainComponent::finishBattle()
{
    int used = 0;
    const auto inSong = projectSids (state.project());
    for (auto& it : battle.sounds().allItems())
        used += inSong.contains (it.sid) ? 1 : 0;
    if (! battle.isOn())
        return;
    const int n = battle.finish();
    toast.show (n == 0      ? juce::String ("Battle finished")
                : used == 0 ? "Battle finished: its " + juce::String (n) + (n == 1 ? " sound is" : " sounds are") + " gone"
                            : "Battle finished: its sounds are gone, but your song keeps the " + juce::String (used) + " it uses",
                [this] { battle.undoFinish(); });
}

void MainComponent::chooseKit()
{
    chooser = std::make_unique<juce::FileChooser> ("Import a battle's kit (ZIP) or sounds", downloads.isDirectory() ? downloads : juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                                   "*.zip;*.wav;*.mp3;*.m4a;*.mp4;*.aac;*.ogg;*.oga;*.opus;*.flac;*.aif;*.aiff;*.wma;*.webm");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
    {
        if (! fc.getResults().isEmpty())
            importKit (fc.getResults());
    });
}

void MainComponent::importKit (const juce::Array<juce::File>& files)
{
    if (! battle.isOn())
        startBattle (false);
    const double maxSeconds = static_cast<double> (settings.get ("smpMax"));
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, files, maxSeconds]
    {
        struct Sound { juce::String sid, name; double dur; int chs; bool isNew; };
        struct Kit { juce::String name; std::vector<Sound> sounds; }; // no name: single sounds
        std::vector<Kit> kits;
        juce::StringArray wrong;
        auto& store = sampler::SampleStore::shared();
        const auto before = store.ids();
        const auto read = [&] (const juce::File& f, Kit& into)
        {
            io::DecodedAudio d;
            if (io::decodeAudioFile (f, d, maxSeconds).failed())
            {
                wrong.add ("couldn't read " + f.getFileName());
                return;
            }
            auto name = io::soundNameFor (f);
            name = name.substring (0, 1).toUpperCase() + name.substring (1);
            const auto sid = store.store (d.channels, d.sampleRate, name);
            into.sounds.push_back ({ sid, name, d.seconds(), static_cast<int> (std::min<size_t> (2, d.channels.size())), ! before.contains (sid) });
        };
        Kit loose;
        for (auto& f : files)
            if (io::isZip (f))
            {
                const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("beatbench-kit", {}, false);
                std::vector<juce::File> sounds;
                if (const auto r = io::unpackSounds (f, temp, sounds); r.failed())
                    wrong.add (r.getErrorMessage());
                else
                {
                    Kit k { io::kitNameFor (f), {} };
                    for (auto& s : sounds)
                        read (s, k);
                    kits.push_back (std::move (k));
                }
                temp.deleteRecursively();
            }
            else
                read (f, loose);
        kits.push_back (std::move (loose));
        juce::MessageManager::callAsync ([self, kits, wrong]
        {
            if (self == nullptr)
                return;
            auto& list = self->battle.sounds();
            int n = 0;
            juce::String where ("Beatbattles");
            for (auto& k : kits)
            {
                if (k.sounds.empty())
                    continue;
                juce::String folder;
                if (k.name.isNotEmpty())
                {
                    folder = list.newFolder ({}, k.name);
                    where = list.folder (folder)->name;
                }
                for (auto& s : k.sounds)
                {
                    if (s.isNew)
                        self->battle.brought (s.sid);
                    list.addItem (s.sid, s.name, folder, s.dur, s.chs);
                    ++n;
                }
                list.setOpen (folder, true);
            }
            self->browser.refresh();
            const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
            juce::String msg = n == 0 ? juce::String ("No sounds came in") : where + " is in: " + juce::String (n) + (n == 1 ? " sound" : " sounds");
            if (! wrong.isEmpty())
                msg << dot << wrong[0] << (wrong.size() > 1 ? " and " + juce::String (wrong.size() - 1) + " more" : juce::String());
            self->toast.show (msg);
        });
    });
}

void MainComponent::addBattleSounds (const juce::StringArray& ids)
{
    // (a kit is about 14 sounds; a folder dropped in by mistake shouldn't bury the rack)
    juce::StringArray made;
    edit ([&] (juce::var& S)
    {
        for (auto& id : ids)
            if (const auto* it = battle.sounds().item (id); it != nullptr && made.size() < 32)
            {
                auto c = newSampler (S, it->sid, it->name);
                js::get (S, "channels").getArray()->add (c);
                made.add (js::get (c, "id").toString());
            }
        if (! made.isEmpty())
            js::set (S, "sel", made[0]);
    });
    if (made.isEmpty())
        return;
    if (! workspace.layout().win ("rack").open)
        workspace.toggle ("rack");
    for (auto& id : made)
        autoRoot (id);
    toast.show (juce::String (made.size()) + (made.size() == 1 ? " sound" : " sounds") + " added to the channel rack" + (ids.size() > made.size() ? " (the first 32)" : ""), [this] { undo (false); });
}

void MainComponent::keepBattleSounds (const juce::StringArray& ids)
{
    juce::String folder;
    for (auto* f : library.folders ({}))
        if (f->name == "Beatbattles")
            folder = f->id;
    if (folder.isEmpty())
        folder = library.newFolder ({}, "Beatbattles");
    int n = 0;
    for (auto& id : ids)
        if (const auto* it = battle.sounds().item (id))
        {
            library.addItem (it->sid, it->name, folder, it->dur, it->chs);
            ++n;
        }
    toast.show (juce::String (n) + (n == 1 ? " sound" : " sounds") + " kept in My sounds, Beatbattles");
}

void MainComponent::lookForKits()
{
    if (! battle.isOn() || looking || ! downloads.isDirectory())
        return;
    looking = true;
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, dir = downloads, since = battle.startedAt()]
    {
        const auto found = io::battleDownloads (dir, since); // (off the message thread: Downloads can be large)
        juce::MessageManager::callAsync ([self, found, since]
        {
            if (self == nullptr)
                return;
            self->looking = false;
            if (self->battle.startedAt() != since)
                return;
            juce::Array<juce::File> files;
            for (auto& a : found)
                if (! self->battle.taken (a.key))
                {
                    self->battle.take (a.key);
                    files.add (a.file);
                }
            if (! files.isEmpty())
                self->importKit (files);
        });
    });
}

void MainComponent::clearOldBattles()
{
    // what finished battles brought and neither the song, a backup nor My sounds uses is deleted (at the
    // start, so Undo and a backup made in the meantime never lose a sound)
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Array<juce::File> texts;
    if (persist)
    {
        for (auto& b : model::Backups (platform::getAppDataFile ("backups")).list())
            texts.add (b.file);
        platform::finishSaves();
        texts.add (platform::getAppDataFile ("autosave.json"));
    }
    juce::Thread::launch ([self, texts]
    {
        juce::StringArray used;
        bool readAll = true;
        for (auto& f : texts)
            if (f.existsAsFile())
            {
                used.add (f.loadFileAsString());
                readAll = readAll && (used[used.size() - 1].isNotEmpty() || f.getSize() == 0);
            }
        juce::MessageManager::callAsync ([self, used, readAll]
        {
            if (self == nullptr || ! readAll)
                return;
            const auto song = model::projectToJson (self->state.project());
            const auto gone = self->battle.leftovers ([&] (const juce::String& sid)
            {
                if (self->library.bySid (sid) != nullptr || song.contains (sid))
                    return true;
                for (auto& t : used)
                    if (t.contains (sid))
                        return true;
                return false;
            });
            for (auto& sid : gone)
                sampler::SampleStore::shared().remove (sid);
        });
    });
}

void MainComponent::backUpLibrary()
{
    // B.saveLibFile: {beatbenchSounds, made, folders, items, samples}
    if (library.count ({}) == 0)
    {
        toast.show ("My sounds is empty: nothing to back up yet");
        return;
    }
    chooser = std::make_unique<juce::FileChooser> ("Back up My sounds", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Beatbench My sounds.json"), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File())
            return;
        f = f.withFileExtension ("json");
        auto d = library.toVar();
        juce::StringArray sids;
        for (auto& it : library.allItems())
            sids.add (it.sid);
        d.getDynamicObject()->setProperty ("beatbenchSounds", 1);
        d.getDynamicObject()->setProperty ("made", juce::Time::getCurrentTime().toISO8601 (true));
        d.getDynamicObject()->setProperty ("samples", sampler::SampleStore::shared().pack (sids));
        const bool ok = f.replaceWithText (juce::JSON::toString (d, true));
        toast.show (ok ? "Saved " + f.getFileName() + " (" + juce::String (f.getSize() / 1e6, 1) + " MB)" : "Could not save " + f.getFullPathName());
    });
}

void MainComponent::restoreLibrary()
{
    chooser = std::make_unique<juce::FileChooser> ("Add sounds from a backup of My sounds", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        if (! fc.getResult().existsAsFile())
            return;
        const auto d = juce::JSON::parse (fc.getResult());
        if (! d.isObject() || ! static_cast<bool> (d.getProperty ("beatbenchSounds", false)))
        {
            toast.show ("That file isn't a backup of My sounds");
            return;
        }
        sampler::SampleStore::shared().unpack (d.getProperty ("samples", {}));
        const int n = library.merge (d);
        toast.show (n > 0 ? juce::String (n) + (n == 1 ? " sound" : " sounds") + " added to My sounds" : juce::String ("Everything in that backup is already in My sounds"));
    });
}

void MainComponent::openMidi (const juce::File& f, bool channelMode, std::optional<std::pair<double, int>> at)
{
    juce::MemoryBlock bytes;
    midi::File m;
    if (! f.loadFileAsData (bytes))
    {
        toast.show ("Could not read " + f.getFileName());
        return;
    }
    if (const auto r = midi::parse (bytes, m); r.failed())
    {
        toast.show (f.getFileName() + " couldn't be read as MIDI: " + r.getErrorMessage());
        return;
    }
    if (m.notes.empty())
    {
        toast.show (f.getFileName() + " has no notes in it");
        return;
    }
    auto chId = js::get (state.project(), "sel").toString();
    const auto ch = model::chan (state.project(), chId);
    if (channelMode && (! js::truthy (ch) || js::get (ch, "type").toString() == "vocal"))
        channelMode = false;
    midiDialog.open (m, f.getFileName(), state.project(), channelMode, chId, at);
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (io::isAudioFile (juce::File (f)) || midi::isMidiFile (juce::File (f)) || io::isZip (juce::File (f)))
            return true;
    return false;
}

bool MainComponent::onAssistant (juce::Point<int> pt) const
{
    return assistant.isVisible() && assistant.getBounds().contains (pt);
}

void MainComponent::fileDragMove (const juce::StringArray& files, int x, int y)
{
    assistant.setDropHint (onAssistant ({ x, y }) && std::any_of (files.begin(), files.end(), [] (auto& f) { return io::isAudioFile (juce::File (f)); }));
}

void MainComponent::fileDragExit (const juce::StringArray&) { assistant.setDropHint (false); }

void MainComponent::filesDropped (const juce::StringArray& paths, int x, int y)
{
    juce::Array<juce::File> files;
    for (auto& p : paths)
        files.add (juce::File (p));
    const juce::Point<int> pt (x, y);
    assistant.setDropHint (false);
    // a song on the assistant: it listens to it
    if (onAssistant (pt))
        for (auto& f : files)
            if (io::isAudioFile (f))
            {
                assistant.hear (f);
                return;
            }
    // a MIDI file: into the selected channel when dropped on the piano roll, at the drop when on the playlist
    for (auto& f : files)
        if (midi::isMidiFile (f))
        {
            const auto g = localPointToGlobal (pt);
            if (roll.isShowing() && roll.getScreenBounds().contains (g))
                openMidi (f, true);
            else if (playlist.isShowing() && playlist.getScreenBounds().contains (g))
                openMidi (f, false, playlist.dropAt (playlist.getLocalPoint (this, pt)));
            else
                openMidi (f);
            return;
        }
    // a kit (ZIP), or anything dropped on Beatbattles: the battle's sounds
    bool zips = false;
    for (auto& f : files)
        zips = zips || io::isZip (f);
    if (zips || (browser.isVisible() && browser.getBounds().contains (pt) && browser.isOnBattle (browser.getLocalPoint (this, pt))))
    {
        importKit (files);
        return;
    }
    // on the browser: into the folder under the drop; on the channel rack: new sampler channels;
    // anywhere else: into My sounds
    if (browser.isVisible() && browser.getBounds().contains (pt))
        importFiles (files, browser.libFolderAt (browser.getLocalPoint (this, pt)), false);
    else if (rack.isShowing() && rack.getScreenBounds().contains (localPointToGlobal (pt)))
        importFiles (files, {}, true);
    else
        importFiles (files, {}, false);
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
    if (key == juce::KeyPress::escapeKey && learnTarget.isNotEmpty())
    {
        learnTarget.clear();
        liveMidi.setLearning (false);
        toast.show ("MIDI learn cancelled");
        return true;
    }
    // Ctrl+letter can arrive as its control character (Ctrl+Z as code 26): use the letter
    const int keyCode = key.getKeyCode();
    const juce::juce_wchar letter = key.getModifiers().isCtrlDown() && keyCode >= 1 && keyCode <= 26 ? static_cast<juce::juce_wchar> ('a' + keyCode - 1)
                                                                                         : juce::CharacterFunctions::toLowerCase (static_cast<juce::juce_wchar> (keyCode));
    const bool ctrlOnly = key.getModifiers().isCommandDown() && ! key.getModifiers().isShiftDown() && ! key.getModifiers().isAltDown();
    const bool ctrlShift = key.getModifiers().isCommandDown() && key.getModifiers().isShiftDown();
    // F4-F9 toggle the windows (F5-F9 as in the web app and FL Studio)
    static const std::pair<int, const char*> keys[] = { { juce::KeyPress::F5Key, "list" }, { juce::KeyPress::F6Key, "rack" },
                                                         { juce::KeyPress::F7Key, "roll" }, { juce::KeyPress::F8Key, "voc" },
                                                         { juce::KeyPress::F9Key, "mix" }, { juce::KeyPress::F4Key, "graph" } };
    for (const auto& [code, id] : keys)
        if (key.getKeyCode() == code && ! key.getModifiers().isAltDown()) // (Alt+F4 closes the app)
        {
            workspace.toggle (id);
            return true;
        }
    if (key == juce::KeyPress (juce::KeyPress::F12Key))
    {
        showDebug();
        return true;
    }
    if (key == juce::KeyPress (juce::KeyPress::F2Key))
    {
        // shell.js: F2 renames the current pattern and picks its colour (the playlist's menu and the
        // rack's Rename button say so)
        rack.renamePatternFromOutside();
        return true;
    }
    // the front window's own keys first (piano roll: selection, copy, paste, nudge)
    if (workspace.layout().front() == "rack" && workspace.layout().win ("rack").open && rack.handleKey (key))
        return true;
    if (workspace.layout().front() == "roll" && workspace.layout().win ("roll").open && roll.handleKey (key, letter))
        return true;
    if (workspace.layout().front() == "list" && workspace.layout().win ("list").open && playlist.handleKey (key, letter))
        return true;
    if (workspace.layout().front() == "smp" && workspace.layout().win ("smp").open && samplerView.handleKey (key, letter))
        return true;
    if (workspace.layout().front() == "graph" && workspace.layout().win ("graph").open && graphView.handleKey (key))
        return true;
    // the keyboard map (settings.js KEYS, "Everywhere")
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == ',' || key.getTextCharacter() == ','))
    {
        showSettings();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && engine.isClipPlaying (previewClip))
    {
        stopPreview(); // a sound from the browser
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
    if (! js::truthy (js::get (js::get (state.project(), "finish"), "on")))
    {
        m.addItem ("Finish the song first (mix and loudness)...", [this] { finishSong(); });
        m.addSeparator();
    }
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
        // the plug-ins' own copies for the render (made here, freed here afterwards)
        auto rp = makeRenderPlugins (rate);
        const auto project = js::deepCopy (state.project());
        juce::Component::SafePointer<MainComponent> self (this);
        // render off the message thread, then write the file and say so
        juce::Thread::launch ([self, project, what, format, rate, tail, kbps, file, rp]() mutable
        {
            double seconds = 0;
            const auto error = renderToFile (project, what, format, rate, tail, kbps, file, &seconds, rp.first, rp.second);
            juce::MessageManager::callAsync ([self, file, error, seconds, keep = std::move (rp)]
            {
                if (self != nullptr)
                    self->toast.show (error.isNotEmpty() ? error : "Exported " + file.getFileName() + " (" + juce::String (seconds, 1) + " s)");
            });
        });
    });
}

juce::String MainComponent::renderToFile (const juce::var& project, const juce::String& what, const juce::String& format, double sampleRate, bool tail, int kbps, const juce::File& file, double* seconds,
                                          std::shared_ptr<const engine::PluginVoices> plugins, std::shared_ptr<const engine::FxChains> fx)
{
    sampler::prepareStretches (project, true); // samples.js smpWait: every stretch made, so the file never gets a stand-in
    engine::SongRenderOptions o;
    o.plugins = std::move (plugins);
    o.fx = std::move (fx);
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

namespace
{
// B.projectSids: the samples the project's sampler channels play
juce::StringArray projectSids (const juce::var& S)
{
    juce::StringArray out;
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "sampler")
                if (const auto sid = js::get (js::get (c, "smp"), "sid").toString(); sid.isNotEmpty())
                    out.addIfNotAlreadyThere (sid);
    return out;
}
} // namespace

void MainComponent::autosaveNow()
{
    syncPluginStates();
    autosaveDue = 0;
    platform::saveLater (platform::getAppDataFile ("autosave.json"), model::projectToJson (state.project()));
}

void MainComponent::openProject (const juce::File& f)
{
    juce::String json;
    model::ProjectFile pf;
    std::vector<std::pair<juce::String, juce::MemoryBlock>> audio;
    auto r = model::loadProjectText (f, json, &audio);
    if (r.wasOk())
        r = model::readProjectText (json, pf);
    if (r.failed())
    {
        toast.show (r.getErrorMessage());
        return;
    }
    samplerView.forgetOpened();
    // the samples it carries: a .bbz's audio/ folder, or a web app bundle's samples (and My sounds)
    int samples = 0;
    auto& store = sampler::SampleStore::shared();
    juce::var names;
    for (auto& [path, bytes] : audio)
        if (path == "audio/samples.json")
            names = juce::JSON::parse (bytes.toString());
    int takes = 0;
    for (auto& [path, bytes] : audio)
        if (path.startsWith ("audio/takes/") && path.endsWith (".wav"))
        {
            // the take's files, as saved (32-bit float WAVs)
            const auto tid = path.fromFirstOccurrenceOf ("audio/takes/", false, false).upToFirstOccurrenceOf (".", false, false);
            const auto tf = path.endsWith (".right.wav") ? vocals::TakeStore::shared().rightFileFor (tid) : vocals::TakeStore::shared().fileFor (tid, path.endsWith (".pre.wav"));
            if (! tf.existsAsFile() && tf.getParentDirectory().createDirectory() && tf.replaceWithData (bytes.getData(), bytes.getSize()) && ! path.endsWith (".pre.wav")
                && ! path.endsWith (".right.wav"))
                ++takes;
        }
    for (auto& [path, bytes] : audio)
        if (path.startsWith ("audio/sm") && path.endsWith (".wav"))
        {
            const auto sid = path.fromFirstOccurrenceOf ("audio/", false, false).upToLastOccurrenceOf (".wav", false, false);
            store.addWav (sid, names.getProperty (sid, "Sample").toString(), bytes);
            ++samples;
        }
    if (pf.bundle.isObject())
    {
        samples += store.unpack (pf.bundle.getProperty ("samples", {}));
        takes += vocals::TakeStore::shared().unpack (pf.bundle.getProperty ("takes", {}));
        if (const auto lib = pf.bundle.getProperty ("lib", {}); lib.isObject())
            library.merge (lib);
    }
    live.stop();
    state.restore (model::projectToJson (pf.project)); // undoable, like loading in the web app
    projectFile = f.hasFileExtension ("bbz") ? f : juce::File();
    settings.set ("lastProject", projectFile.getFullPathName());
    markSaved(); // (a MIDI file or older project opened as Untitled: nothing to save yet)
    toast.show ("Opened " + f.getFileName() + (samples > 0 ? " with " + juce::String (samples) + (samples == 1 ? " sample" : " samples") : juce::String())
                    + (takes > 0 ? " and " + juce::String (takes) + (takes == 1 ? " vocal take" : " vocal takes") : juce::String())
                    + ". Ctrl+Z goes back to what you had.",
                [this] { undo (false); });
}

void MainComponent::saveProject (bool askForFile)
{
    syncPluginStates();
    const auto write = [this] (juce::File f)
    {
        f = f.withFileExtension ("bbz");
        // the samples it plays go in too (audio/<sid>.wav, names in audio/samples.json)
        std::vector<std::pair<juce::String, juce::MemoryBlock>> audio;
        auto* names = new juce::DynamicObject();
        for (const auto& sid : projectSids (state.project()))
        {
            sampler::SampleStore::shared().find (sid);
            juce::MemoryBlock mb;
            if (sampler::SampleStore::shared().fileFor (sid).loadFileAsData (mb))
            {
                audio.emplace_back ("audio/" + sid + ".wav", std::move (mb));
                names->setProperty (sid, sampler::SampleStore::shared().nameOf (sid));
            }
        }
        if (auto* takes = js::get (state.project(), "takes").getArray())
            for (auto& t : *takes)
            {
                const auto id = js::get (t, "id").toString();
                vocals::TakeStore::shared().find (id);
                for (const bool pre : { false, true })
                {
                    juce::MemoryBlock mb;
                    if (vocals::TakeStore::shared().fileFor (id, pre).loadFileAsData (mb))
                        audio.emplace_back ("audio/takes/" + id + (pre ? ".pre.wav" : ".wav"), std::move (mb));
                }
                if (juce::MemoryBlock mb; vocals::TakeStore::shared().rightFileFor (id).loadFileAsData (mb))
                    audio.emplace_back ("audio/takes/" + id + ".right.wav", std::move (mb)); // a stereo audio track's right side
            }
        if (! audio.empty())
        {
            const auto j = juce::JSON::toString (juce::var (names));
            audio.emplace_back ("audio/samples.json", juce::MemoryBlock (j.toRawUTF8(), j.getNumBytesAsUTF8()));
        }
        else
            delete names;
        if (const auto r = model::saveBbz (f, model::projectToJson (state.project()), audio); r.failed())
        {
            toast.show (r.getErrorMessage());
            return;
        }
        projectFile = f;
        settings.set ("lastProject", f.getFullPathName());
        markSaved();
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

void MainComponent::newProject()
{
    // undoable: Ctrl+Z brings the old project back (B.restore)
    live.stop();
    state.restore (model::projectToJson (model::blank (16, static_cast<double> (settings.get ("newBpm")))));
    projectFile = juce::File();
    settings.set ("lastProject", juce::String());
    markSaved();
    toast.show ("New empty project", [this] { undo (false); });
}

void MainComponent::showProjectMenu()
{
    juce::PopupMenu m;
    m.addItem ("New empty project", [this] { newProject(); });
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
    m.addItem ("Import MIDI file...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Import a MIDI file", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi;*.kar;*.rmi;*.smf");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile())
                openMidi (fc.getResult());
        });
    });
    m.addItem ("Export for the web app (.json)...", [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Save a web app project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Beatbench project.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            f = f.withFileExtension ("json");
            // vocals.js vocBundle: the project and the samples it plays (the web app opens it with them)
            auto* d = new juce::DynamicObject();
            d->setProperty ("beatbench", 2);
            d->setProperty ("id", juce::String::toHexString (juce::Time::currentTimeMillis()) + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
            d->setProperty ("made", juce::Time::getCurrentTime().toISO8601 (true));
            d->setProperty ("project", juce::JSON::parse (model::projectToJson (state.project())));
            juce::StringArray takeIds;
            if (auto* tk = js::get (state.project(), "takes").getArray())
                for (auto& t : *tk)
                    takeIds.add (js::get (t, "id").toString());
            d->setProperty ("takes", vocals::TakeStore::shared().pack (takeIds));
            auto* presets = new juce::DynamicObject();
            presets->setProperty ("voc", juce::Array<juce::var>());
            presets->setProperty ("asc", juce::Array<juce::var>());
            d->setProperty ("presets", juce::var (presets));
            d->setProperty ("samples", sampler::SampleStore::shared().pack (projectSids (state.project())));
            toast.show (f.replaceWithText (juce::JSON::toString (juce::var (d), true)) ? "Saved " + f.getFileName() : "Could not save " + f.getFullPathName());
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

void MainComponent::runAutopilot()
{
    // it plays every part to itself, which takes seconds in a bigger project: in the background, on a copy
    if (autopilotStop != nullptr)
        autopilotStop->store (true); // (what it was listening to has changed)
    autopilotStop = std::make_shared<std::atomic<bool>> (false);
    juce::Component::SafePointer<MainComponent> self (this);
    autopilotPool.addJob ([self, copy = js::deepCopy (state.project()), stop = autopilotStop]() mutable
    {
        const auto sig = sidechain::signature (copy);
        const auto r = sidechain::run (copy, stop.get());
        juce::MessageManager::callAsync ([self, copy, stop, sig, r]
        {
            if (self == nullptr || self->autopilotStop != stop)
                return; // (a newer one is on its way)
            self->autopilotStop = nullptr;
            if (sidechain::signature (self->state.project()) == sig) // (else the timer listens again)
                self->autopilotHeard (copy, r);
        });
    });
}

void MainComponent::autopilotHeard (const juce::var& heard, const sidechain::AutopilotResult& r)
{
    // autopilot's settings are not an undo step of their own (as in the web app): they go in with the
    // project's last step
    auto& S = state.project();
    if (! r.ran)
        return;
    sidechain::apply (S, heard, r);
    ++autopilotRuns;
    autopilotSig = sidechain::signature (S);
    const auto ms = [] (double v) { return juce::String (juce::roundToInt (v * 1000)) + " ms"; };
    juce::StringArray set;
    if (r.curve)
        set.add ("the curve to match it");
    if (r.len > 0)
        set.add ("length " + juce::String (r.len) + (r.len == 1 ? " step" : " steps"));
    if (r.split > 0)
        set.add ("the split at " + juce::String (r.split) + " Hz");
    if (r.depths > 0)
        set.add (juce::String (r.depths) + (r.depths == 1 ? " depth" : " depths") + " from how much each sound overlaps the kick");
    sidechainView.autopilotText = (r.kickName.isNotEmpty() ? r.kickName + ": " + ms (r.punch) + " punch, " + ms (r.tail) + " tail, body around " + juce::String (juce::roundToInt (r.f0)) + " Hz. "
                                                           : juce::String ("No kick to listen to, so depths come from each sound on its own. "))
                                + (set.isEmpty() ? juce::String() : "Set " + set.joinIntoString (", ") + ".");
    state.changed();
}

std::vector<float> MainComponent::pickInput (const std::vector<float>& a, const std::vector<float>& b, int& chosen) { return bb::pickInput (a, b, chosen); }

juce::String MainComponent::addTake (std::vector<float> raw, double sr, const juce::String& chId0, std::vector<float> pre, const juce::String& name0, std::vector<float> right)
{
    // vocals.js addTake: a take on the track, a clip at the start marker on its lane
    auto chId = chId0;
    state.commit();
    auto& S = state.project();
    if (! js::get (S, "takes").isArray())
        js::set (S, "takes", juce::Array<juce::var>());
    if (! js::truthy (model::chan (S, chId)))
    {
        auto c = model::mkVocal();
        model::newVocalDefaults (c, settings.get ("newVocPreset").toString(), static_cast<bool> (settings.get ("newVocClean")), settings.get ("vocPresets"));
        js::get (S, "channels").getArray()->add (c);
        chId = js::get (c, "id").toString();
    }
    int n = 1;
    for (auto& t : *js::get (S, "takes").getArray())
        n += js::get (t, "ch").toString() == chId ? 1 : 0;
    const auto id = juce::Uuid().toString().substring (0, 8);
    const auto name = name0.isNotEmpty() ? name0 : "Take " + juce::String (n);
    auto tk = js::object();
    js::set (tk, "id", id);
    js::set (tk, "ch", chId);
    js::set (tk, "name", name);
    js::set (tk, "dur", raw.size() / sr);
    js::set (tk, "sr", sr);
    js::get (S, "takes").getArray()->add (tk);
    vocals::TakeStore::shared().put (id, std::move (raw), sr, std::move (pre), std::move (right));
    // the lane: where this track's takes already are, else the first empty track, else a new one
    auto* clips = js::get (S, "clips").getArray();
    auto* tracks = js::get (S, "tracks").getArray();
    int lane = -1;
    for (auto& k : *clips)
        if (lane < 0 && js::truthy (js::get (k, "a")) && js::get (model::take (S, js::get (k, "a")), "ch").toString() == chId)
            lane = static_cast<int> (js::toNumber (k, "t"));
    for (int t = 0; lane < 0 && t < tracks->size(); ++t)
    {
        bool used = false;
        for (auto& k : *clips)
            used = used || static_cast<int> (js::toNumber (k, "t")) == t;
        if (! used)
            lane = t;
    }
    if (lane < 0)
    {
        auto lane0 = js::object();
        js::set (lane0, "name", "Track " + juce::String (tracks->size() + 1));
        js::set (lane0, "mute", false);
        tracks->add (lane0);
        lane = tracks->size() - 1;
    }
    auto k = js::object();
    js::set (k, "a", id);
    js::set (k, "t", lane);
    js::set (k, "s", js::toNumber (S, "start") * 16);
    clips->add (k);
    const double end = std::ceil ((js::toNumber (k, "s") + model::clipLen (S, k)) / 16) + 2;
    if (end > js::toNumber (S, "bars"))
        js::set (S, "bars", end);
    state.changed();
    return name;
}

void MainComponent::toggleVocalRecord (const juce::String& chId)
{
    if (! vocalRecording)
    {
        // count-in: the room on its own (for noise clean-up), then the song plays and the take begins
        vocalRecording = true;
        vrec = {};
        feedbackWatch.reset();
        feedbackSaid = false;
        vrec.channel = chId;
        vrec.counting = true;
        const auto chv = model::chan (state.project(), chId);
        if (js::get (chv, "type").toString() == "audio")
            vrec.input = js::get (chv, "input").toString().isEmpty() ? juce::String ("1") : js::get (chv, "input").toString();
        if (live.isPlaying())
            togglePlay();
        engine.startRecording();
        if (vrec.input.isEmpty())
        {
            engine.setMonitoring (static_cast<bool> (settings.get ("vocMon")));
            updateMonitorFx();
        } // (an audio track is heard through its own strip while armed)
        vrec.countMs = countInMs();
        vrec.startMs = juce::Time::getMillisecondCounterHiRes();
        playCountIn();
        const int beats = juce::roundToInt (vrec.countMs / (60000.0 / std::max (40.0, static_cast<double> (js::get (state.project(), "bpm")))));
        const juce::String verb = vrec.input.isEmpty() ? "sing" : "play";
        toast.show (beats > 0 ? "Count-in: " + verb + " after the " + juce::String (beats) + " clicks" : "Recording: " + verb);
        juce::Component::SafePointer<MainComponent> self (this);
        juce::Timer::callAfterDelay (static_cast<int> (vrec.countMs), [self]
        {
            if (self == nullptr || ! self->vocalRecording)
                return;
            self->engine.takeRecorded (self->vrec.pre, self->vrec.pre2);
            self->vrec.counting = false;
            self->togglePlay();
        });
        vocalView.refresh();
        return;
    }
    vocalRecording = false;
    engine.stopRecording();
    engine.setMonitoring (false);
    engine.setMonitorFx (nullptr);
    engine.takeRecorded (vrec.raw, vrec.raw2);
    std::vector<float> right;
    if (vrec.input.isNotEmpty())
    {
        // an audio track: the input it records, both sides for stereo; no room sound to keep
        if (vrec.input == "2")
            vrec.raw = vrec.raw2;
        else if (vrec.input == "stereo")
            right = vrec.raw2;
        vrec.pre.clear();
        vrec.pre2.clear();
    }
    // the input with the voice on it (the other is often empty: a mic in Input 1 only)
    int chosen = 0;
    if (vrec.input.isEmpty())
        vrec.raw = pickInput (vrec.raw, vrec.raw2, chosen);
    if (vrec.input.isNotEmpty() || chosen == 1 || vrec.pre2.empty())
        vrec.pre2.clear();
    else if (chosen == 2)
        std::swap (vrec.pre, vrec.pre2);
    else
        for (size_t i = 0; i < vrec.pre.size() && i < vrec.pre2.size(); ++i)
            vrec.pre[i] = .5f * (vrec.pre[i] + vrec.pre2[i]);
    if (live.isPlaying())
        togglePlay();
    vocalView.refresh();
    if (vrec.counting)
    {
        engine.stopClip(); // the count-in's clicks
        return;            // stopped during the count-in: nothing to keep
    }
    // line the take up with the beat: what was heard came out late by the render-ahead and the output,
    // and the singing came in late by the input's latency (the mic's own device when it has one)
    double lat = live.aheadTime() + static_cast<double> (settings.get ("recOffset")) / 1000;
    double sr = engine.getSampleRate();
    if (auto* d = deviceManager.getCurrentAudioDevice())
        lat += (d->getOutputLatencyInSamples() + (mic != nullptr ? 0 : d->getInputLatencyInSamples())) / std::max (1.0, d->getCurrentSampleRate());
    if (mic != nullptr)
    {
        sr = mic->getCurrentSampleRate(); // the take keeps the mic's rate; playback converts it
        lat += mic->getInputLatencyInSamples() / std::max (1.0, sr);
    }
    const auto skip = static_cast<size_t> (std::max (0.0, lat * sr));
    if (vrec.raw.size() <= skip + static_cast<size_t> (sr * .4))
    {
        toast.show ("That was too short to keep. Press Record and sing for a bit longer.");
        return;
    }
    std::vector<float> raw (vrec.raw.begin() + static_cast<long> (skip), vrec.raw.end());
    if (right.size() > skip)
        right.erase (right.begin(), right.begin() + static_cast<long> (skip));
    else
        right.clear();
    float peak = 0;
    size_t clipped = 0;
    for (const auto* side : { &raw, &right }) // (a stereo take: either side counts)
        for (auto v : *side)
        {
            peak = std::max (peak, std::abs (v));
            clipped += std::abs (v) > .985f ? 1 : 0;
        }
    if (peak < .001f) // under -60 dB: nothing came in
    {
        if (mic != nullptr)
            toast.show ("No sound came in from " + mic->getName() + ". Check it is plugged in and not muted, and that Windows lets desktop apps use the microphone (Settings, Privacy, Microphone). The level meter under Record shows what comes in.");
        else
        {
            auto* d = deviceManager.getCurrentAudioDevice();
            toast.show ("No sound came in" + (d != nullptr ? " from " + d->getName() : juce::String())
                        + ". Check the mic is plugged into Input 1 or 2, its gain knob is turned up, and +48V is on for a condenser mic. A mic on the PC itself (a headset) can be picked under Mic. The level meter under Record shows what comes in.");
        }
        return;
    }
    const auto name = addTake (std::move (raw), sr, vrec.channel, std::move (vrec.pre), {}, std::move (right));
    toast.show (name + " recorded"
                    + (clipped > vrec.raw.size() * 2e-4 ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "it clipped: move back from the mic or turn its level down"
                       : peak < .05f ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "it came in very quiet: move closer or turn the mic up" : juce::String()),
                [this] { undo (false); });
}

void MainComponent::applyAhead()
{
    // how far ahead the live player renders (Settings > Audio engine): live notes are heard that much later
    const auto mode = settings.get ("engine").toString();
    const double sr = std::max (1.0, engine.getSampleRate());
    int block = 512;
    if (auto* d = deviceManager.getCurrentAudioDevice())
        block = d->getCurrentBufferSizeSamples();
    const double b = block / sr;
    // one device block (the callback takes that much at once) plus a margin of quanta for the renderer
    live.setAhead (mode == "fast" ? b + 128 / sr : mode == "stable" ? std::max (.04, 2 * b) : std::max (b + 384 / sr, .008));
}

void MainComponent::showMidiPanel()
{
    liveMidi.refresh();
    midiPanel.open (liveMidi.devices(), state.project(), static_cast<double> (settings.get ("midiRecQ")));
}

void MainComponent::drainMidi()
{
    if (const auto ctrls = liveMidi.takeControls(); ! ctrls.empty())
        handleControls (ctrls);
    const auto seen = liveMidi.takeSeen();
    if (seen.empty())
        return;
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double stepSec = model::stepSec (state.project());
    for (auto& s : seen)
    {
        if (s.on)
        {
            toolbar.flashMidi ("MIDI: the last note came from " + s.deviceName + ". Click for inputs, routes, splits and layers");
            lastMidiDevices.addIfNotAlreadyThere (s.deviceName);
            midiPanel.noteSeen (s.deviceId);
            if (midiPanel.isVisible() && midiPanel.learning())
                midiPanel.learnNote (s.note);
        }
        if (! recording || ! live.isPlaying())
            continue;
        // the step that was being heard when the key moved
        const double step = live.currentStep() - (nowMs - s.timeMs) / 1000 / std::max (1e-3, stepSec);
        if (s.on)
            for (auto& [ch, note] : s.targets)
                take.push_back ({ ch, note, s.velocity, step, -1, s.firstKey });
        else
            for (auto& n : take)
                if (n.key == s.firstKey && n.end < 0)
                    n.end = step;
    }
}

double MainComponent::countInMs() const
{
    // the vocal studio's Count-in switch (on unless switched off) and Settings' length (1 or 2 bars)
    const bool on = ! settings.get ("vocCount").isBool() || static_cast<bool> (settings.get ("vocCount"));
    const auto len = settings.get ("countIn");
    const double bars = on ? std::max (0.0, len.isVoid() ? 1.0 : static_cast<double> (len)) : 0.0;
    return bars * 4 * 60000.0 / std::max (40.0, static_cast<double> (js::get (state.project(), "bpm")));
}

void MainComponent::playCountIn()
{
    const double ms = countInMs();
    if (ms <= 0)
        return;
    const double sr = std::max (8000.0, engine.getSampleRate()), beat = 60.0 / std::max (40.0, static_cast<double> (js::get (state.project(), "bpm")));
    const int beats = juce::roundToInt (ms / 1000 / beat);
    // the song is heard the render-ahead after Play: the clicks start that late too
    const double lead = live.aheadTime();
    const auto snd = settings.get ("metroSound").toString();
    const int kind = snd == "wood" ? 1 : snd == "beep" ? 2 : 0;
    const auto volV = settings.get ("metroVol");
    const float vol = volV.isVoid() ? .7f : static_cast<float> (static_cast<double> (volV));
    const bool accent = settings.get ("metroAccent").isVoid() || static_cast<bool> (settings.get ("metroAccent"));
    auto clip = std::make_shared<AudioEngine::Clip>();
    const auto n = static_cast<size_t> ((lead + beats * beat) * sr);
    clip->left.assign (n, 0.0f);
    for (int i = 0; i < beats; ++i)
    {
        const auto c = engine::metronomeClick (sr, kind, i % 4 == 0 && accent, vol);
        const auto at = static_cast<size_t> ((lead + i * beat) * sr);
        for (size_t k = 0; k < c.size() && at + k < n; ++k)
            clip->left[at + k] += c[k];
    }
    clip->right = clip->left;
    engine.playClip (std::move (clip));
}

juce::String MainComponent::armedTrack() const
{
    if (auto* chans = js::get (state.project(), "channels").getArray())
        for (auto& c : *chans)
            if (js::get (c, "type").toString() == "audio" && js::truthy (js::get (c, "arm")))
                return js::get (c, "id").toString();
    return {};
}

void MainComponent::syncArm()
{
    // the armed audio track hears its input through its strip (and effects); nothing armed: nothing
    const auto id = armedTrack();
    const auto in = js::get (model::chan (state.project(), id), "input").toString();
    engine.inputFeed().mode = id.isEmpty() ? 0 : in == "2" ? 2 : in == "stereo" ? 3 : 1;
    live.setInputStrip (&engine.inputFeed(), id);
}

void MainComponent::toggleRecord()
{
    if (! recording && ! vocalRecording)
        if (const auto armed = armedTrack(); armed.isNotEmpty())
        {
            // an armed audio track: its recording (count-in, then the song) and the MIDI keyboards' notes alongside
            recording = true;
            take.clear();
            toolbar.setRecording (true);
            toggleVocalRecord (armed);
            return;
        }
    if (recording && vocalRecording && vrec.input.isNotEmpty())
    {
        recording = false;
        toolbar.setRecording (false);
        toggleVocalRecord (vrec.channel);
        commitTake();
        return;
    }
    if (! recording)
    {
        recording = true;
        take.clear();
        toolbar.setRecording (true);
        const auto into = js::get (state.project(), "mode").toString() == "song" ? juce::String ("Recording into new patterns at the playhead: play your MIDI keyboards")
                                                                                 : "Recording into " + js::get (model::curPat (state.project()), "name").toString() + ": play your MIDI keyboards";
        // the same count-in as the vocal studio, when starting from stopped
        const double ms = live.isPlaying() ? 0 : countInMs();
        if (ms > 0)
        {
            countingIn = true;
            playCountIn();
            const int beats = juce::roundToInt (ms / (60000.0 / std::max (40.0, static_cast<double> (js::get (state.project(), "bpm")))));
            toast.show ("Count-in: play after the " + juce::String (beats) + " clicks");
            juce::Component::SafePointer<MainComponent> self (this);
            juce::Timer::callAfterDelay (static_cast<int> (ms), [self, into]
            {
                if (self == nullptr || ! self->recording || ! self->countingIn)
                    return;
                self->countingIn = false;
                if (! self->live.isPlaying())
                    self->togglePlay();
                self->toast.show (into);
            });
            return;
        }
        if (! live.isPlaying())
            togglePlay();
        toast.show (into);
        return;
    }
    recording = false;
    toolbar.setRecording (false);
    if (countingIn)
    {
        // stopped during the count-in: nothing played yet
        countingIn = false;
        engine.stopClip();
        return;
    }
    commitTake();
}

void MainComponent::commitTake()
{
    // what was played, into the channels it played: the current pattern (overdub) in Pattern mode, new
    // patterns at the playhead in Song mode; one undo step
    const double cur = live.isPlaying() ? live.currentStep() : -1;
    for (auto& n : take)
        if (n.end < 0)
            n.end = cur >= n.start ? cur : n.start + 1;
    take.erase (std::remove_if (take.begin(), take.end(), [] (const RecNote& n) { return n.start < 0; }), take.end());
    if (take.empty())
        return;
    const double q = static_cast<double> (settings.get ("midiRecQ"));
    const auto qs = [q] (double x) { return q > 0 ? std::round (x / q) * q : std::round (x * 8) / 8; };
    juce::StringArray chans;
    for (auto& n : take)
        chans.addIfNotAlreadyThere (n.channel);
    const bool song = js::get (state.project(), "mode").toString() == "song";
    int count = 0;
    edit ([&] (juce::var& S)
    {
        if (! song)
        {
            auto p = model::curPat (S);
            const double len = js::toNumber (p, "len");
            for (auto& n : take)
            {
                auto cell = model::cell (p, n.channel);
                if (! js::get (cell, "notes").isArray())
                    js::set (cell, "notes", juce::Array<juce::var>());
                const double s = std::fmod (std::max (0.0, qs (n.start)), len);
                auto x = js::object();
                js::set (x, "p", n.note);
                js::set (x, "s", s);
                js::set (x, "l", std::max (.125, std::min (len - s, qs (n.end) - qs (n.start))));
                js::set (x, "v", std::round (n.velocity * 100) / 100);
                js::get (cell, "notes").getArray()->add (x);
                ++count;
            }
            return;
        }
        auto* tracks = js::get (S, "tracks").getArray();
        auto* clips = js::get (S, "clips").getArray();
        for (auto& chId : chans)
        {
            double a = 1e9, b = 0;
            for (auto& n : take)
                if (n.channel == chId)
                {
                    a = std::min (a, qs (n.start));
                    b = std::max (b, qs (n.end));
                }
            const double start = std::floor (std::max (0.0, a) / 16) * 16, len = std::clamp (std::ceil ((b - start) / 16) * 16, 16.0, 256.0);
            auto p = model::mkPat (js::get (model::chan (S, chId), "name").toString() + " take", len);
            js::set (p, "color", js::get (model::chan (S, chId), "color"));
            auto cell = model::cell (p, chId);
            js::set (cell, "notes", juce::Array<juce::var>());
            for (auto& n : take)
                if (n.channel == chId && qs (n.start) - start < len)
                {
                    auto x = js::object();
                    js::set (x, "p", n.note);
                    js::set (x, "s", std::max (0.0, qs (n.start) - start));
                    js::set (x, "l", std::max (.125, qs (n.end) - qs (n.start)));
                    js::set (x, "v", std::round (n.velocity * 100) / 100);
                    js::get (cell, "notes").getArray()->add (x);
                    ++count;
                }
            js::get (S, "patterns").getArray()->add (p);
            // the first track with nothing there yet
            int t = -1;
            for (int i = 0; i < tracks->size() && t < 0; ++i)
            {
                bool free = true;
                for (auto& k : *clips)
                    if (static_cast<int> (js::toNumber (k, "t")) == i && model::clipOk (S, k) && js::toNumber (k, "s") < start + len
                        && js::toNumber (k, "s") + model::clipLen (S, k) > start)
                        free = false;
                if (free)
                    t = i;
            }
            if (t < 0)
            {
                auto tk = js::object();
                js::set (tk, "name", "Track " + juce::String (tracks->size() + 1));
                js::set (tk, "mute", false);
                tracks->add (tk);
                t = tracks->size() - 1;
            }
            auto k = js::object();
            js::set (k, "t", t);
            js::set (k, "s", start);
            js::set (k, "p", js::get (p, "id"));
            clips->add (k);
        }
    });
    take.clear();
    juce::StringArray names;
    for (auto& c : chans)
        names.add (js::get (model::chan (state.project(), c), "name").toString());
    toast.show ("Recorded " + juce::String (count) + (count == 1 ? " note" : " notes") + " into " + names.joinIntoString (", "), [this] { undo (false); });
}

void MainComponent::togglePlay()
{
    if (live.isPlaying() && recording)
    {
        recording = false;
        toolbar.setRecording (false);
        commitTake();
    }
    if (live.isPlaying())
        live.stop();
    else
    {
        stopPreview();
        live.play();
    }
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

void MainComponent::updateMonitorFx()
{
    // vocals.js: the monitor goes through the track's live effects when Settings say so
    const auto ch = model::chan (state.project(), vrec.channel);
    if (! vocalRecording || ! static_cast<bool> (settings.get ("monitorFx")) || ! js::truthy (ch))
    {
        engine.setMonitorFx (nullptr);
        return;
    }
    engine.setMonitorFx (std::make_shared<AudioEngine::MonitorFx> (std::max (8000.0, engine.getSampleRate()), model::effectiveFx (js::get (ch, "vox")),
                                                                   js::isNullish (js::get (ch, "vol")) ? .85 : js::toNumber (js::get (ch, "vol")),
                                                                   js::toNumber (js::get (ch, "pan"))));
}

void MainComponent::syncPlugins()
{
    // every vst3 channel gets its instance (made from the catalogue entry, its saved state restored);
    // instances of channels that went away are retired (freed here, a little later)
    const double sr = engine.getSampleRate() > 0 ? engine.getSampleRate() : 48000;
    const bool rateChanged = sr != pluginRate;
    pluginRate = sr;
    engine::PluginVoices next;
    std::map<juce::String, juce::String> keys;
    bool changed = rateChanged;
    {
        for (auto& [id, c, mix] : model::mixStrips (state.project())) // (a pattern's own mix of it: the same instrument once more, set alike)
        {
            if (js::get (c, "type").toString() != "vst3")
                continue;
            const auto plug = js::get (c, "plug");
            const auto key = js::get (plug, "id").toString();
            keys[id] = key;
            if (! rateChanged && pluginKeyOf.count (id) != 0 && pluginKeyOf[id] == key && pluginVoices.count (id) != 0)
            {
                next[id] = pluginVoices[id];
                continue;
            }
            changed = true;
            const auto desc = pluginCatalog->find (key);
            if (! desc)
                continue; // not on this computer: the channel keeps its state and stays silent
            juce::String err;
            auto inst = makePlugin (plug, sr, err);
            if (const auto first = next.find (model::channelOfStrip (id)); inst != nullptr && first != next.end())
            {
                juce::MemoryBlock now; // as the channel's own is set at this moment
                first->second->instance().getStateInformation (now);
                inst->setStateInformation (now.getData(), static_cast<int> (now.getSize()));
            }
            if (inst == nullptr)
            {
                toast.show (js::get (c, "name").toString() + ": the plug-in could not be loaded (" + err + ")");
                continue;
            }
            next[id] = std::make_shared<engine::PluginVoice> (std::move (inst));
        }
    }
    for (auto& [id, pv] : pluginVoices)
        if (next.count (id) == 0 || next[id] != pv)
        {
            changed = true;
            pluginWindows.erase (id);
            retiredPlugins.emplace_back (juce::Time::getMillisecondCounterHiRes() + 2000, pv);
        }
    if (changed)
    {
        pluginVoices = next;
        pluginKeyOf = keys;
    }
    syncFx (rateChanged); // (it links what is set alike, the instruments too)
    if (! changed)
        return;
    live.setPlugins (std::make_shared<const engine::PluginVoices> (pluginVoices));
}

std::unique_ptr<juce::AudioPluginInstance> MainComponent::makePlugin (const juce::var& plug, double sr, juce::String& err, bool offline)
{
    // from the catalogue entry, with the saved state, prepared at the device rate in blocks of 128
    const auto desc = pluginCatalog->find (js::get (plug, "id").toString());
    if (! desc)
    {
        err = "not on this computer";
        return {};
    }
    auto inst = vst3.createInstanceFromDescription (*desc, sr, 128, err);
    if (inst == nullptr)
        return {};
    juce::MemoryBlock mb;
    if (const auto st = js::get (plug, "state").toString(); st.isNotEmpty() && mb.fromBase64Encoding (st))
        inst->setStateInformation (mb.getData(), static_cast<int> (mb.getSize()));
    inst->enableAllBuses();
    inst->setNonRealtime (offline); // an export: the plug-in may take its time (and use its best quality)
    inst->setRateAndBufferSizeDetails (sr, 128);
    inst->prepareToPlay (sr, 128);
    return inst;
}

std::pair<std::shared_ptr<const engine::PluginVoices>, std::shared_ptr<const engine::FxChains>> MainComponent::makeRenderPlugins (double sr)
{
    syncPluginStates(); // what the plug-ins are set to now
    auto voices = std::make_shared<engine::PluginVoices>();
    auto fx = std::make_shared<engine::FxChains>();
    auto& S = state.project();
    juce::String err;
    {
        for (auto& [id, c, mix] : model::mixStrips (S))
        {
            if (js::get (c, "type").toString() == "vst3")
                if (auto inst = makePlugin (js::get (c, "plug"), sr, err, true))
                    (*voices)[id] = std::make_shared<engine::PluginVoice> (std::move (inst));
            if (auto* l = js::get (mix, "fx").getArray())
                for (auto& slot : *l)
                    if (auto inst = makePlugin (slot, sr, err, true))
                    {
                        auto f = std::make_shared<engine::PluginFx> (std::move (inst));
                        f->bypass = js::truthy (js::get (slot, "bypass"));
                        f->uid = js::get (slot, "uid").toString();
                        (*fx)[id].slots.push_back (f);
                    }
        }
    }
    if (auto* l = js::get (S, "masterFx").getArray())
        for (auto& slot : *l)
            if (auto inst = makePlugin (slot, sr, err, true))
            {
                auto f = std::make_shared<engine::PluginFx> (std::move (inst));
                f->bypass = js::truthy (js::get (slot, "bypass"));
                f->uid = js::get (slot, "uid").toString();
                fx->operator[] ("master").slots.push_back (f);
            }
    return { voices->empty() ? nullptr : voices, fx->empty() ? nullptr : fx };
}

void MainComponent::syncFx (bool rateChanged)
{
    // each strip's slots (a channel's fx, the project's masterFx) as chains of instances; a slot keeps
    // its instance while it stays; its bypass follows the project
    const double sr = pluginRate;
    auto& S = state.project();
    model::ownEffectIds (S); // (a cloned channel's effects are its own)
    std::vector<std::pair<juce::String, juce::var>> strips;
    for (auto& s : model::mixStrips (S))
        if (js::get (s.mix, "fx").isArray() && js::get (s.mix, "fx").size() > 0)
            strips.emplace_back (s.id, js::get (s.mix, "fx"));
    if (js::get (S, "masterFx").isArray() && js::get (S, "masterFx").size() > 0)
        strips.emplace_back ("master", js::get (S, "masterFx"));
    juce::String sig = juce::String (sr);
    for (auto& [id, list] : strips)
    {
        sig << "|" << id << ":";
        for (auto& slot : *list.getArray())
            sig << js::get (slot, "uid").toString() << ",";
    }
    // bypass switches never need new instances
    for (auto& [id, list] : strips)
        for (auto& slot : *list.getArray())
            if (auto it = fxSlots.find (js::get (slot, "uid").toString()); it != fxSlots.end())
                it->second->bypass = js::truthy (js::get (slot, "bypass"));
    if (sig == fxSignature && ! rateChanged)
    {
        linkEffects();
        return;
    }
    fxSignature = sig;
    auto chains = std::make_shared<engine::FxChains>();
    std::map<juce::String, std::shared_ptr<engine::PluginFx>> keep;
    for (auto& [id, list] : strips)
        for (auto& slot : *list.getArray())
        {
            const auto uid = js::get (slot, "uid").toString();
            std::shared_ptr<engine::PluginFx> fx;
            if (auto it = fxSlots.find (uid); it != fxSlots.end() && ! rateChanged)
                fx = it->second;
            else
            {
                juce::String err;
                auto inst = makePlugin (slot, sr, err);
                if (inst == nullptr)
                    continue; // missing here: the slot keeps its state and is skipped
                fx = std::make_shared<engine::PluginFx> (std::move (inst));
            }
            fx->bypass = js::truthy (js::get (slot, "bypass"));
            fx->uid = uid;
            keep[uid] = fx;
            (*chains)[id].slots.push_back (fx);
        }
    for (auto& [uid, fx] : fxSlots)
        if (keep.count (uid) == 0 || keep[uid] != fx)
        {
            pluginWindows.erase ("fx:" + uid);
            retiredFx.emplace_back (juce::Time::getMillisecondCounterHiRes() + 2000, fx);
        }
    fxSlots = keep;
    live.setFx (chains);
    linkEffects();
    refreshPluginWindows();
}

// The effects that are set alike follow each other from now on
void MainComponent::linkEffects()
{
    std::vector<engine::LinkedPlugins::One> all;
    juce::String sig;
    for (auto& [uid, fx] : fxSlots)
        if (const auto slot = model::effectSlot (state.project(), uid); js::truthy (js::get (slot, "linked")))
        {
            all.push_back ({ js::get (slot, "group").toString(), &fx->instance(), fx });
            sig << uid << ":" << juce::String::toHexString (reinterpret_cast<juce::pointer_sized_int> (fx.get())) << ",";
        }
    // an instrument that plays into several strips is one instrument
    for (auto& [id, pv] : pluginVoices)
        if (id.contains ("@"))
            for (auto& one : { model::channelOfStrip (id), id })
                if (auto it = pluginVoices.find (one); it != pluginVoices.end() && ! sig.contains ("inst:" + one + ":"))
                {
                    all.push_back ({ "inst:" + model::channelOfStrip (id), &it->second->instance(), it->second });
                    sig << "inst:" << one << ":" << juce::String::toHexString (reinterpret_cast<juce::pointer_sized_int> (it->second.get())) << ",";
                }
    if (sig == linkSignature)
        return;
    linkSignature = sig;
    linkedFx.set (std::move (all));
}

juce::String MainComponent::stripName (const juce::String& strip) const
{
    return strip == "master" ? juce::String ("the whole song") : model::stripName (state.project(), strip);
}

void MainComponent::addEffect (const juce::String& strip, const juce::String& pluginId)
{
    const auto desc = pluginCatalog->find (pluginId);
    if (! desc)
        return;
    const auto uid = juce::Uuid().toString().substring (0, 8);
    edit ([&] (juce::var& S)
    {
        model::addEffectTo (S, strip, js::obj ({ { "uid", uid }, { "id", pluginId }, { "name", desc->name }, { "state", "" }, { "bypass", false } }));
    });
    toast.show (desc->name + " added. It affects " + model::affectsText (state.project(), uid), [this] { undo (false); });
}

// The question "What should it affect?" about a sound (or none)
ui::EffectPlacesAsk MainComponent::scopeQuestion (const juce::String& channel, const juce::String& patternId, const juce::StringArray& on) const
{
    const auto& S = state.project();
    ui::EffectPlacesAsk a;
    if (const auto c = model::chan (S, channel); c.isObject())
    {
        a.channel = channel;
        a.channelName = js::get (c, "name").toString();
        if (model::canOwnMix (c) && js::get (S, "patterns").size() > 1)
            a.pattern = js::get (patternId.isNotEmpty() ? model::pat (S, patternId) : model::curPat (S), "name").toString();
    }
    if (on.contains ("master"))
        a.sounds.push_back ({ "master", "The whole song", ui::colours::coral, true });
    if (auto* chans = js::get (S, "channels").getArray())
        for (auto& c : *chans)
        {
            const auto id = js::get (c, "id").toString();
            a.sounds.push_back ({ id, js::get (c, "name").toString(), juce::Colour::fromString ("ff" + js::get (c, "color").toString().trimCharactersAtStart ("#")), on.contains (id) });
        }
    return a;
}

void MainComponent::askEffectPlaces (const juce::String& pluginId, const juce::String& channel, juce::Rectangle<int> near)
{
    const auto desc = pluginCatalog->find (pluginId);
    if (! desc)
        return;
    const juce::Component::SafePointer<MainComponent> self (this);
    auto a = scopeQuestion (channel, {}, { channel });
    a.plugin = desc->name;
    a.button = "Add";
    a.scope = a.channel.isNotEmpty() ? model::EffectScope::everyPattern : model::EffectScope::song;
    a.onDone = [self, pluginId, channel] (model::EffectScope scope, const juce::StringArray& channels, bool linked)
    {
        if (self == nullptr)
            return;
        // on one sound first, then where it should be
        const auto first = scope == model::EffectScope::song ? juce::String ("master") : scope == model::EffectScope::several ? channels[0] : channel;
        self->addEffect (first, pluginId);
        const auto list = model::effectList (self->state.project(), first);
        auto uid = js::get (list[list.size() - 1], "uid").toString();
        if (scope != model::EffectScope::song)
            uid = self->setEffectScope (uid, scope, channels, linked);
        self->showEffectWindow (uid); // (there is nothing to hear before it is set)
    };
    juce::CallOutBox::launchAsynchronously (ui::makeEffectPlaces (std::move (a)), near, nullptr);
}

void MainComponent::changeEffectPlaces (const juce::String& uid, juce::Rectangle<int> near)
{
    const auto& S = state.project();
    const auto slot = model::effectSlot (S, uid);
    if (! slot.isObject())
        return;
    const auto now = model::effectAffects (S, uid);
    // the sound it is about: the one it is on, else the one picked in the mixer or the rack
    juce::String channel = now.channels.isEmpty() ? js::get (S, "sel").toString() : now.channels[0], pattern;
    for (auto& p : model::effectPlaces (S, uid))
    {
        if (p.uid == uid && p.strip != "master")
            channel = model::channelOfStrip (p.strip);
        if (now.scope == model::EffectScope::thisPattern)
            pattern = p.strip.fromFirstOccurrenceOf ("@", false, false);
    }
    auto on = now.channels;
    if (now.song && ! on.isEmpty())
        on.add ("master");
    if (on.isEmpty())
        on.add (channel);
    const juce::Component::SafePointer<MainComponent> self (this);
    auto a = scopeQuestion (channel, pattern, on);
    a.plugin = js::get (slot, "name").toString();
    a.button = "OK";
    a.scope = now.scope;
    a.linked = now.scope != model::EffectScope::several || js::truthy (js::get (slot, "linked"));
    a.onDone = [self, uid, pattern] (model::EffectScope scope, const juce::StringArray& channels, bool linked) { if (self != nullptr) self->setEffectScope (uid, scope, channels, linked, pattern); };
    juce::CallOutBox::launchAsynchronously (ui::makeEffectPlaces (std::move (a)), near, nullptr);
}

juce::String MainComponent::setEffectScope (const juce::String& uid, model::EffectScope scope, const juce::StringArray& channels, bool linked, const juce::String& pattern)
{
    syncPluginStates(); // (the copies start as it is set now)
    const auto name = js::get (model::effectSlot (state.project(), uid), "name").toString();
    juce::String left = uid;
    edit ([&] (juce::var& S) { left = model::setEffectScope (S, uid, scope, channels, linked, pattern); });
    if (linked)
        if (auto it = fxSlots.find (left); it != fxSlots.end())
            linkedFx.copyAll (it->second->instance());
    refreshPluginWindows();
    toast.show (name + " affects " + model::affectsText (state.project(), left), [this] { undo (false); });
    return left;
}

void MainComponent::removeEffect (const juce::String& strip, const juce::String& uid)
{
    const auto name = js::get (model::effectSlot (state.project(), uid), "name").toString();
    juce::String other; // the same one somewhere else
    for (auto& p : model::effectPlaces (state.project(), uid))
        if (p.uid != uid)
            other = p.uid;
    edit ([&] (juce::var& S)
    {
        if (auto* list = model::effectList (S, strip).getArray())
            for (int i = list->size(); --i >= 0;)
                if (js::get (list->getReference (i), "uid").toString() == uid)
                    list->remove (i);
    });
    refreshPluginWindows();
    toast.show (name + " is off " + stripName (strip) + (other.isNotEmpty() ? ". It still affects " + model::affectsText (state.project(), other) : juce::String()), [this] { undo (false); });
}

void MainComponent::refreshPluginWindows()
{
    for (auto& [key, w] : pluginWindows)
        if (auto* p = dynamic_cast<ui::PluginWindow*> (w.get()))
            p->refresh();
}

void MainComponent::showEffectWindow (const juce::String& uid)
{
    const auto it = fxSlots.find (uid);
    if (it == fxSlots.end())
    {
        toast.show ("That plug-in isn't on this computer (or couldn't be loaded): scan for plug-ins in Settings > Plug-ins.");
        return;
    }
    const auto key = "fx:" + uid;
    if (auto w = pluginWindows.find (key); w != pluginWindows.end())
    {
        w->second->toFront (true);
        return;
    }
    auto* ed = it->second->instance().createEditorAndMakeActive();
    if (ed == nullptr)
    {
        toast.show ("This plug-in has no window of its own");
        return;
    }
    pluginWindows[key] = std::make_unique<ui::PluginWindow> (js::get (model::effectSlot (state.project(), uid), "name").toString(), ed,
                                                            [this, uid] { return model::affectsText (state.project(), uid); },
                                                            [this, uid] (juce::Component& at) { changeEffectPlaces (uid, at.getScreenBounds()); },
                                                            [this, uid] { return ! js::truthy (js::get (model::effectSlot (state.project(), uid), "bypass")); },
                                                            [this, uid]
    {
        edit ([&] (juce::var& S) { const auto s = model::effectSlot (S, uid); js::set (s, "bypass", ! js::truthy (js::get (s, "bypass"))); });
        refreshPluginWindows();
    },
                                                            [this, key, uid]
    {
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<MainComponent> (this), key, uid]
        {
            if (self == nullptr)
                return;
            // what isn't a knob goes along now (a loaded sample, a drawn curve)
            if (auto slot = self->fxSlots.find (uid); slot != self->fxSlots.end())
                self->linkedFx.copyAll (slot->second->instance());
            self->syncPluginStates();
            self->pluginWindows.erase (key);
        });
    });
}

void MainComponent::paramMenu (juce::PopupMenu& into, juce::AudioProcessor& p, const std::function<void (int, const juce::String&, float)>& pick)
{
    // the parameters that can be automated, 32 to a submenu when there are many
    std::vector<int> idx;
    const auto& ps = p.getParameters();
    for (int i = 0; i < ps.size(); ++i)
        if (ps[i]->isAutomatable())
            idx.push_back (i);
    const auto add = [&] (juce::PopupMenu& m, size_t from, size_t to)
    {
        for (auto k = from; k < to; ++k)
        {
            auto* q = ps[idx[k]];
            m.addItem (q->getName (60), [pick, i = idx[k], n = q->getName (60), v = q->getValue()] { pick (i, n, v); });
        }
    };
    if (idx.size() <= 32)
        add (into, 0, idx.size());
    else
        for (size_t g = 0; g < idx.size(); g += 32)
        {
            juce::PopupMenu sub;
            const auto e = std::min (idx.size(), g + 32);
            add (sub, g, e);
            into.addSubMenu (ps[idx[g]]->getName (24) + " ... " + ps[idx[e - 1]]->getName (24), sub);
        }
    if (idx.empty())
        into.addItem ("(no parameters to automate)", false, false, [] {});
}

juce::AudioProcessor* MainComponent::pluginFor (const juce::String& strip, const juce::String& slot)
{
    if (slot == "inst")
    {
        auto it = pluginVoices.find (strip);
        return it != pluginVoices.end() ? &it->second->instance() : nullptr;
    }
    auto it = fxSlots.find (slot);
    return it != fxSlots.end() ? &it->second->instance() : nullptr;
}

void MainComponent::addPluginLane (const juce::String& strip, const juce::String& slot, int index, const juce::String& name, float value)
{
    // a lane from the parameter's value now, flat over the song (as shell.js addAuto)
    auto& S = state.project();
    const auto k = "plug:" + slot + ":" + juce::String (index);
    if (auto* autos = js::get (S, "autos").getArray())
        for (auto& a : *autos)
            if (js::get (a, "ch").toString() == strip && js::get (a, "k").toString() == k)
            {
                toast.show ("Already automated: " + model::autoName (S, a));
                return;
            }
    juce::var lane;
    edit ([&] (juce::var& P)
    {
        if (! js::get (P, "autos").isArray())
            js::set (P, "autos", juce::Array<juce::var>());
        lane = js::obj ({ { "id", model::nid() }, { "ch", strip }, { "k", k }, { "name", name },
                          { "pts", juce::Array<juce::var> { js::obj ({ { "s", 0.0 }, { "v", value } }), js::obj ({ { "s", model::songLen (P) }, { "v", value } }) } } });
        js::get (P, "autos").getArray()->add (lane);
    });
    toast.show ("Automation lane added: " + model::autoName (state.project(), lane) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "click the lane to add points");
}

void MainComponent::learnPluginParam (const juce::String& strip, const juce::String& slot, int index, const juce::String& name)
{
    learnTarget = "plug:" + strip + ":" + slot + ":" + juce::String (index) + ":" + name.replace (":", " ");
    liveMidi.setLearning (true);
    toast.show ("MIDI learn: move a knob on your controller for " + midi::label (state.project(), learnTarget) + " (Escape cancels)");
}

// A plug-in on a strip: everything it can do, by name
void MainComponent::effectMenu (const juce::String& strip, const juce::String& uid, juce::Rectangle<int> at)
{
    const auto list = model::effectList (state.project(), strip);
    int i = -1;
    const int n = list.isArray() ? list.size() : 0;
    for (int k = 0; k < n; ++k)
        if (js::get (list[k], "uid").toString() == uid)
            i = k;
    if (i < 0)
        return;
    const bool off = js::truthy (js::get (list[i], "bypass")), here = fxSlots.count (uid) != 0;
    const auto change = [this, strip] (std::function<void (juce::Array<juce::var>&)> f)
    {
        edit ([&] (juce::var& S)
        {
            if (auto* a = model::effectList (S, strip).getArray())
                f (*a);
        });
    };
    juce::PopupMenu m;
    m.addSectionHeader (js::get (list[i], "name").toString() + " affects " + model::affectsText (state.project(), uid));
    m.addItem ("Open it", here, false, [this, uid] { showEffectWindow (uid); });
    m.addItem ("Change what it affects...", [this, uid, at] { changeEffectPlaces (uid, at); });
    m.addItem (off ? "Switch on" : "Switch off", [change, i] { change ([i] (auto& a) { js::set (a.getReference (i), "bypass", ! js::truthy (js::get (a[i], "bypass"))); }); });
    m.addSeparator();
    m.addItem ("Move up (the sound goes through it earlier)", i > 0, false, [change, i] { change ([i] (auto& a) { a.swap (i, i - 1); }); });
    m.addItem ("Move down (later)", i + 1 < n, false, [change, i] { change ([i] (auto& a) { a.swap (i, i + 1); }); });
    if (here)
    {
        juce::PopupMenu learn;
        paramMenu (learn, fxSlots[uid]->instance(), [this, strip, uid] (int k, const juce::String& pn, float) { learnPluginParam (strip == "master" ? juce::String ("g") : strip, uid, k, pn); });
        m.addSubMenu ("MIDI learn a parameter", learn);
    }
    m.addSeparator();
    m.addItem ("Remove", [this, strip, uid] { removeEffect (strip, uid); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (at));
}

// Which plug-in? It goes on this strip, and its window opens
void MainComponent::addEffectMenu (const juce::String& strip, juce::Rectangle<int> at)
{
    juce::PopupMenu m;
    m.addSectionHeader (strip == "master" ? juce::String ("Add to the whole song") : "Add to " + stripName (strip));
    auto fx = pluginCatalog->effects();
    std::sort (fx.begin(), fx.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    for (auto& d : fx)
        m.addItem (d.name + (d.manufacturerName.isNotEmpty() ? "  (" + d.manufacturerName + ")" : juce::String()), [this, strip, pid = d.createIdentifierString()]
        {
            addEffect (strip, pid);
            const auto list = model::effectList (state.project(), strip);
            if (list.isArray() && list.size() > 0)
                showEffectWindow (js::get (list[list.size() - 1], "uid").toString());
        });
    if (! fx.empty())
        m.addSeparator();
    m.addItem ("Find free plug-ins...", [this] { freePlugins(); });
    m.addItem (fx.empty() ? "Scan for plug-ins..." : "Plug-in settings...", [this] { settingsPanel.showSection ("plug"); settingsPanel.setVisible (true); settingsPanel.toFront (true); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (at));
}

void MainComponent::giveOwnMix (const juce::String& chId, bool own)
{
    syncPluginStates(); // (it starts as the plug-ins are set now)
    const auto pattern = model::curPat (state.project());
    const auto name = js::get (model::chan (state.project(), chId), "name").toString(), where = js::get (pattern, "name").toString();
    edit ([&] (juce::var& S) { model::setOwnMix (S, chId, js::get (pattern, "id").toString(), own); });
    toast.show (own ? name + " has its own mix and plug-ins in " + where + " now" : name + " in " + where + " uses the shared mix again", [this] { undo (false); });
}

void MainComponent::syncPluginStates()
{
    for (auto& [id, pv] : pluginVoices)
    {
        auto plug = js::get (model::chan (state.project(), id), "plug");
        if (! plug.isObject())
            continue;
        juce::MemoryBlock mb;
        pv->instance().getStateInformation (mb);
        js::set (plug, "state", mb.toBase64Encoding());
    }
    // the effect slots
    auto& S = state.project();
    std::vector<juce::var> lists { js::get (S, "masterFx") };
    for (auto& s : model::mixStrips (S))
        lists.push_back (js::get (s.mix, "fx"));
    for (auto& l : lists)
        if (auto* a = l.getArray())
            for (auto& slot : *a)
                if (auto it = fxSlots.find (js::get (slot, "uid").toString()); it != fxSlots.end())
                {
                    juce::MemoryBlock mb;
                    it->second->instance().getStateInformation (mb);
                    js::set (slot, "state", mb.toBase64Encoding());
                }
}

void MainComponent::addPluginChannel (const juce::String& pluginId)
{
    const auto desc = pluginCatalog->find (pluginId);
    if (! desc)
        return;
    juce::String id;
    edit ([&] (juce::var& S)
    {
        auto c = model::mkSampler ({}, desc->name.substring (0, 40));
        if (auto* o = c.getDynamicObject())
            o->removeProperty ("smp");
        js::set (c, "type", "vst3");
        js::set (c, "color", sampler::sampleColour (desc->name));
        js::set (c, "plug", js::obj ({ { "id", pluginId }, { "name", desc->name }, { "vendor", desc->manufacturerName }, { "state", "" } }));
        js::get (S, "channels").getArray()->add (c);
        id = js::get (c, "id").toString();
        js::set (S, "sel", id);
    });
    if (! workspace.layout().win ("rack").open)
        workspace.toggle ("rack");
    toast.show (desc->name + " added" + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "play it from the piano roll or a MIDI keyboard", [this] { undo (false); });
}

void MainComponent::showPluginWindow (const juce::String& chId)
{
    // the plug-in's own editor, in a window of its own (closing it keeps its state in the project)
    auto it = pluginVoices.find (chId);
    if (it == pluginVoices.end())
    {
        toast.show ("That plug-in isn't on this computer (or couldn't be loaded): scan for plug-ins in Settings > Plug-ins.");
        return;
    }
    if (auto w = pluginWindows.find (chId); w != pluginWindows.end())
    {
        w->second->toFront (true);
        return;
    }
    auto* ed = it->second->instance().createEditorAndMakeActive();
    if (ed == nullptr)
    {
        toast.show ("This plug-in has no window of its own");
        return;
    }
    struct Win final : juce::DocumentWindow
    {
        Win (const juce::String& name, std::function<void()> closed)
            : DocumentWindow (name, juce::Colour (0xff1b1f26), DocumentWindow::closeButton), onClosed (std::move (closed)) {}
        void closeButtonPressed() override { onClosed(); }
        std::function<void()> onClosed;
    };
    auto w = std::make_unique<Win> (js::get (model::chan (state.project(), chId), "name").toString(), [this, chId]
    {
        juce::MessageManager::callAsync ([this, chId]
        {
            if (auto pv = pluginVoices.find (chId); pv != pluginVoices.end())
                linkedFx.copyAll (pv->second->instance()); // (what isn't a knob goes along to a pattern's own mix)
            syncPluginStates();
            pluginWindows.erase (chId);
        });
    });
    w->setUsingNativeTitleBar (true);
    w->setContentOwned (ed, true);
    w->setResizable (ed->isResizable(), false);
    w->setAlwaysOnTop (true);
    w->centreWithSize (w->getWidth(), w->getHeight());
    w->setVisible (true);
    pluginWindows[chId] = std::move (w);
}

ui::FreePluginsHost MainComponent::freePluginsHost()
{
    ui::FreePluginsHost h;
    h.catalog = pluginCatalog.get();
    h.installer = pluginInstaller.get();
    h.rescan = [self = juce::Component::SafePointer<MainComponent> (this)] { if (self != nullptr) self->scanPlugins (false); };
    h.scanning = [self = juce::Component::SafePointer<MainComponent> (this)] { return self != nullptr && self->pluginScanning.load(); };
    h.add = [self = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& id, bool instrument)
    {
        if (self == nullptr)
            return;
        if (instrument)
        {
            self->addPluginChannel (id);
            return;
        }
        // an effect: on which channels?
        const auto sel = js::get (self->state.project(), "sel").toString();
        self->askEffectPlaces (id, sel, juce::Rectangle<int> (1, 1).withPosition (juce::Desktop::getMousePosition()));
    };
    return h;
}

void MainComponent::finishSong (const ui::FinishAsk& ask)
{
    ui::FinishHost h;
    h.state = &state;
    h.renderPlugins = [self = juce::Component::SafePointer<MainComponent> (this)] (double rate)
    {
        return self != nullptr ? self->makeRenderPlugins (rate) : decltype (self->makeRenderPlugins (rate)) {};
    };
    h.prepare = [] (const juce::var& project) { sampler::prepareStretches (project, true); };
    if (const auto& f = assistant::lastHeard())
    {
        h.heard = f->sound;
        h.heardName = f->name;
    }
    ui::showFinish (this, h, ask);
}

void MainComponent::aiVocal (const ui::AiVocalAsk& ask)
{
    ui::AiVocalHost h;
    const juce::Component::SafePointer<MainComponent> self (this);
    static const juce::String shelf ("AI vocals");
    h.keep = [self] (const voice::Made& m) -> juce::String
    {
        if (self == nullptr || m.channels.empty() || m.channels.front().empty())
            return {};
        auto& lib = self->library;
        juce::String folder;
        for (auto* f : lib.folders ({}))
            if (f->name == shelf)
                folder = f->id;
        if (folder.isEmpty())
            folder = lib.newFolder ({}, shelf);
        const auto sid = sampler::SampleStore::shared().store (m.channels, m.sampleRate, m.name);
        lib.addItem (sid, m.name, folder, static_cast<double> (m.channels.front().size()) / m.sampleRate, static_cast<int> (m.channels.size()));
        lib.setRoot (sid, m.root.value_or (60)); // (spoken: a step plays it as it is)
        lib.setOpen ({}, true);
        self->browser.refresh();
        return sid;
    };
    h.remove = [self] (const juce::String& sid)
    {
        if (self == nullptr)
            return;
        if (const auto* it = self->library.bySid (sid))
            self->library.deleteItems (juce::StringArray (it->id));
        self->browser.refresh();
    };
    h.use = [self] (const juce::String& sid, std::optional<int> root)
    {
        if (self == nullptr)
            return;
        const auto* it = self->library.bySid (sid);
        self->addSampler (sid, it != nullptr ? it->name : sampler::SampleStore::shared().nameOf (sid), root.value_or (60));
    };
    h.play = [self] (const juce::String& sid) { if (self != nullptr) self->previewSample (sid); };
    h.hear = [self] (const voice::Made& m)
    {
        if (self == nullptr || m.channels.empty())
            return;
        // at the device's rate, as loud as a sound from My sounds is previewed
        const double ratio = m.sampleRate / self->engine.getSampleRate();
        const auto at = [ratio] (const std::vector<float>& x)
        {
            auto in = x;
            in.resize (x.size() + 64, 0.0f); // (the last samples need some after them)
            std::vector<float> y (static_cast<size_t> (static_cast<double> (x.size()) / ratio));
            juce::LagrangeInterpolator().process (ratio, in.data(), y.data(), static_cast<int> (y.size()));
            juce::FloatVectorOperations::multiply (y.data(), .72f, static_cast<int> (y.size()));
            return y;
        };
        auto clip = std::make_shared<AudioEngine::Clip>();
        clip->left = at (m.channels.front());
        clip->right = m.channels.size() > 1 ? at (m.channels.back()) : clip->left;
        self->previewClip = clip.get();
        self->engine.playClip (std::move (clip));
    };
    h.stop = [self] { if (self != nullptr) self->stopPreview(); };
    h.isPlaying = [self] { return self != nullptr && self->engine.isClipPlaying (self->previewClip); };
    h.song = [self] (voice::Ask& a)
    {
        if (self == nullptr)
            return;
        const auto k = assistant::songKey (self->state.project());
        a.key = k.root;
        a.minor = ! k.scale.contains ("maj") && k.scale != "mixolydian" && k.scale != "lydian";
        a.bpm = static_cast<double> (js::get (self->state.project(), "bpm"));
        a.feel = assistant::songFeel (self->state.project());
    };
    ui::showAiVocal (this, h, ask);
}

ui::GraphHost MainComponent::graphHost()
{
    ui::GraphHost h; // (all of it is used on the message thread, by a view this owns)
    h.load = [this] { return js::get (state.project(), "graph"); };
    h.save = [this] (const juce::var& v, bool gesture) { edit ([&] (juce::var& S) { js::set (S, "graph", v); }, gesture); };
    h.tune = [this] { return assistant::tuneOf (state.project()); };
    h.sampleRate = [this] { return engine.getSampleRate(); };
    h.tell = [this] (const juce::String& s) { toast.show (s, [this] { undo (false); }); };
    h.play = [this] (ui::GraphHost::Loop l)
    {
        auto clip = std::make_shared<AudioEngine::Clip>();
        for (auto& s : l.sound)
            s *= .7f; // (about as loud as the song)
        clip->left = std::move (l.sound);
        clip->right = clip->left;
        clip->loops = clip->joins = true;
        clip->loopFrom = l.loopFrom;
        clip->startAt = l.startAt;
        clip->keepsPlace = l.keepsPlace;
        graphClip = clip.get();
        engine.playClip (std::move (clip));
    };
    h.stop = [this]
    {
        if (engine.isClipPlaying (graphClip))
            engine.fadeClip();
        graphClip = nullptr;
    };
    h.isPlaying = [this] { return engine.isClipPlaying (graphClip); };
    h.played = [this] { return engine.clipPlayed(); };
    h.songBeat = [this]() -> std::optional<double>
    {
        if (! live.isPlaying())
            return {};
        return std::max (0.0, live.currentStep()) / 4;
    };
    h.setTempo = [this] (double bpm)
    {
        edit ([bpm] (juce::var& S) { js::set (S, "bpm", bpm); });
        toast.show ("The song is at " + juce::String (juce::roundToInt (bpm)) + " BPM now", [this] { undo (false); });
    };
    // a new pattern as long as the graph, each line a sampler channel that plays its loop from the first step
    h.useSounds = [this] (const juce::String& title, int bars, std::vector<ui::GraphHost::Part> parts)
    {
        if (parts.empty())
            return toast.show ("There is nothing to hear in it yet");
        const auto n = static_cast<int> (parts.size());
        juce::StringArray sids;
        for (auto& p : parts)
            sids.add (sampler::SampleStore::shared().store ({ std::move (p.sound) }, 44100, p.name));
        edit ([&] (juce::var& S)
        {
            const auto pattern = model::mkPat (title, bars * 16);
            js::get (S, "patterns").getArray()->add (pattern);
            js::set (S, "cur", js::get (pattern, "id"));
            js::set (S, "mode", "pattern"); // (Play plays it)
            for (int i = 0; i < n; ++i)
            {
                const auto& p = parts[static_cast<size_t> (i)];
                auto c = newSampler (S, sids[i], p.name);
                js::set (c, "color", "#" + p.colour.toDisplayString (false).toLowerCase());
                js::set (c, "vol", p.volume);
                js::set (js::get (js::get (c, "smp"), "fit"), "beats", bars * 4.0); // (so that it follows the tempo)
                js::get (S, "channels").getArray()->add (c);
                js::get (model::cell (pattern, js::get (c, "id").toString()), "steps").getArray()->set (0, 1.0);
                if (i == 0)
                    js::set (S, "sel", js::get (c, "id"));
            }
        });
        workspace.show ("rack");
        toast.show ("\"" + title + "\" is a new pattern with " + (n == 1 ? juce::String ("1 sound") : juce::String (n) + " sounds"), [this] { undo (false); });
    };
    // the same pattern as notes: each line an instrument made of its own sound
    h.useNotes = [this] (const juce::String& title, int bars, std::vector<ui::GraphHost::Tune> lines)
    {
        if (lines.empty())
            return toast.show ("There are no notes in it yet");
        const auto n = static_cast<int> (lines.size());
        int count = 0;
        edit ([&] (juce::var& S)
        {
            const auto pattern = model::mkPat (n == 1 ? title + ": " + lines.front().name : title, bars * 16);
            js::get (S, "patterns").getArray()->add (pattern);
            js::set (S, "cur", js::get (pattern, "id"));
            js::set (S, "mode", "pattern"); // (Play plays it)
            bool first = true;
            for (auto& one : lines)
                for (size_t k = 0; k < one.voices.size(); ++k)
                {
                    auto& v = one.voices[k];
                    const auto name = one.name + (k > 0 ? " " + juce::String (static_cast<int> (k) + 1) : juce::String());
                    auto c = newSampler (S, sampler::SampleStore::shared().store ({ std::move (v.sound) }, v.sampleRate, name), name);
                    graph::applyTo (c, v);
                    js::set (c, "ownName", true);
                    js::set (c, "color", "#" + one.colour.toDisplayString (false).toLowerCase());
                    js::set (c, "vol", one.volume);
                    js::get (S, "channels").getArray()->add (c);
                    juce::Array<juce::var> list;
                    for (auto& x : v.notes)
                        list.add (js::obj ({ { "p", x.pitch }, { "s", x.start }, { "l", x.length }, { "v", x.velocity } }));
                    count += list.size();
                    js::set (model::cell (pattern, js::get (c, "id").toString()), "notes", list);
                    if (std::exchange (first, false))
                        js::set (S, "sel", js::get (c, "id"));
                }
        });
        workspace.show ("roll");
        toast.show ("\"" + title + "\" is a new pattern: " + (n == 1 ? juce::String() : juce::String (n) + " sounds, ") + juce::String (count) + (count == 1 ? " note" : " notes"), [this] { undo (false); });
    };
    return h;
}

void MainComponent::freePlugins (const juce::String& set, const juce::String& search) { ui::showFreePlugins (this, freePluginsHost(), set, search); }

juce::StringArray MainComponent::pluginFolders() const
{
    auto f = plugins::defaultFolders();
    if (auto* a = settings.get ("pluginFolders").getArray())
        for (auto& v : *a)
            f.addIfNotAlreadyThere (v.toString());
    return f;
}

void MainComponent::scanPlugins (bool full)
{
    // each plug-in file is loaded by the helper next to Beatbench.exe, off the message thread
    if (pluginScanning.exchange (true))
        return;
    const auto helper = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("bb-plugin-scan.exe");
    if (! helper.existsAsFile())
    {
        pluginScanning = false;
        pluginScanStatus = "The plug-in scanner (bb-plugin-scan.exe) is missing next to Beatbench.exe: reinstall Beatbench.";
        return;
    }
    pluginScanStatus = "Looking for plug-ins...";
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, cat = pluginCatalog, helper, folders = pluginFolders(), full]
    {
        const int n = cat->rescan (helper, folders, full, [self] (int done, int total, const juce::String& file)
        {
            juce::MessageManager::callAsync ([self, done, total, file]
            {
                if (self != nullptr && file.isNotEmpty())
                    self->pluginScanStatus = "Scanning " + juce::String (done + 1) + " of " + juce::String (total) + ": " + juce::File (file).getFileNameWithoutExtension();
            });
        });
        const auto broken = static_cast<int> (cat->broken().size());
        juce::MessageManager::callAsync ([self, n, broken]
        {
            if (self == nullptr)
                return;
            self->pluginScanStatus = juce::String (n) + (n == 1 ? " plug-in" : " plug-ins") + " found" + (broken > 0 ? ", " + juce::String (broken) + " broken" : juce::String());
            self->pluginScanning = false;
            self->toast.show (self->pluginScanStatus);
        });
    });
}

void MainComponent::applySetting (const juce::String& key)
{
    const bool all = key == "*";
    if (all || key == "meters")
        mixerView.light = settings.get ("meters").toString() == "light";
    if (key == "vocMon" && vocalRecording)
        engine.setMonitoring (static_cast<bool> (settings.get ("vocMon"))); // the Monitor button, also while recording
    if (key == "monitorFx")
        updateMonitorFx();
    if (all || key == "metro" || key == "metroVol" || key == "metroSound" || key == "metroAccent")
    {
        // the metronome (audio.js click): on or off from the toolbar, its sound from Settings > Audio
        const auto snd = settings.get ("metroSound").toString();
        const int kind = snd == "wood" ? 1 : snd == "beep" ? 2 : 0;
        const auto volV = settings.get ("metroVol");
        const float vol = volV.isVoid() ? .7f : static_cast<float> (static_cast<double> (volV));
        const bool accent = settings.get ("metroAccent").isVoid() || static_cast<bool> (settings.get ("metroAccent"));
        const bool on = static_cast<bool> (settings.get ("metro"));
        live.setMetronome (on, kind, vol, accent);
        toolbar.setActive ("metro", on);
        if (key == "metroSound")
        {
            // settings.js testMetro: four beats of it at the song's tempo
            const double sr = std::max (8000.0, engine.getSampleRate()), beat = 60.0 / std::max (40.0, static_cast<double> (js::get (state.project(), "bpm")));
            auto clip = std::make_shared<AudioEngine::Clip>();
            const auto n = static_cast<size_t> ((3 * beat + .1) * sr);
            clip->left.assign (n, 0.0f);
            for (int i = 0; i < 4; ++i)
            {
                const auto c = engine::metronomeClick (sr, kind, i == 0 && accent, vol);
                const auto at = static_cast<size_t> (i * beat * sr);
                for (size_t k = 0; k < c.size() && at + k < n; ++k)
                    clip->left[at + k] += c[k];
            }
            clip->right = clip->left;
            engine.playClip (std::move (clip));
        }
    }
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
    if (all || key == "engine")
        applyAhead();
    if (all || key == "undo")
        state.setUndoLimit (static_cast<int> (settings.get ("undo")));
    if (all || key == "time")
        toolbar.setClockDisplay (settings.get ("time").toString() == "clock");
    if (all || key == "smpSnap" || key == "smpHear")
        samplerView.setOptions (static_cast<bool> (settings.get ("smpSnap")), static_cast<bool> (settings.get ("smpHear")));
    static const juce::StringArray working { "smpSnap", "smpHear", "smpRoot", "audition", "accent", "tips", "knob", "wheelKnobs", "time", "undo", "lastProject", "expKbps", "expRate", "expTail", "bkEvery", "bkKeep", "newBpm", "midiOff", "midiRecQ", "ascPresets", "countIn", "recOffset", "engine", "updates", "smpPreview", "smpMax", "lesson" };
    if (! all && ! working.contains (key))
        toast.show ("Saved. It takes effect when its feature arrives.");
}

void MainComponent::lesson (const juce::String& genre)
{
    if (genre == "stop")
        return lessonPanel.end();
    const auto saved = settings.get ("lesson").toString();
    const auto last = saved.upToFirstOccurrenceOf (":", false, false);
    const int step = saved.fromFirstOccurrenceOf (":", false, false).getIntValue();
    tour.end();
    // a small window: the assistant would cover the windows it points at (the card finds a place of its own then)
    if (showAssistant && workspace.getWidth() < 640)
        setSidePanels (showBrowser, false);
    if (genre == "continue" && last.isNotEmpty())
        lessonPanel.start (last, step);
    else if (genre.isEmpty() || genre == "continue")
        lessonPanel.choose (last, step);
    else
    {
        const auto id = assistant::lessonGenreIn (genre);
        const auto& all = assistant::lessonGenres();
        if (std::any_of (all.begin(), all.end(), [&genre] (auto& g) { return g.id == genre; }))
            lessonPanel.start (genre);
        else if (id.isNotEmpty())
            lessonPanel.start (id);
        else
            lessonPanel.choose (last, step);
    }
}

void MainComponent::showHelpMenu()
{
    juce::PopupMenu m;
    m.addItem ("Learn to make a beat (tutorial)...", [this] { lesson ({}); });
    m.addItem ("Free plug-ins...", [this] { freePlugins(); });
    m.addSeparator();
    m.addItem ("Report a problem...", [this] { ui::showReport (this, reportText(), [this] { toast.show ("Copied. Paste it (Ctrl+V) in the bug reports channel."); }); });
    m.addItem ("Join the Discord", [] { juce::URL (ui::discordInvite).launchInDefaultBrowser(); });
    m.addItem ("Check for updates", [this] { checkForUpdates (true); });
    m.addItem ("About Beatbench", [this] { ui::showAbout (this); });
    m.addSeparator();
    m.addItem ("Debug: audio device and sound A/B (F12)", [this] { showDebug(); });
    m.addItem ("Reset the window layout", [this] { workspace.layout().resetToDefaults(); workspace.resized(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolbar));
}

juce::String MainComponent::reportText()
{
    // what helps to find a problem, and nothing about the user, their files or the project
    juce::String t;
    t << "**What I did:** \n\n**What happened:** \n\n**What I expected:** \n\n"
      << "Beatbench: " BB_VERSION_STRING "\nSystem: " << juce::SystemStats::getOperatingSystemName()
      << "\nCPU: " << juce::SystemStats::getCpuModel().trim() << " (" << juce::SystemStats::getNumPhysicalCpus() << " cores), "
      << juce::roundToInt (juce::SystemStats::getMemorySizeInMegabytes() / 1024.0) << " GB memory\n";
    if (auto* d = deviceManager.getCurrentAudioDevice())
        t << "Sound: " << d->getTypeName() << ", " << d->getName() << ", " << juce::String (d->getCurrentSampleRate(), 0) << " Hz, " << d->getCurrentBufferSizeSamples() << " samples\n";
    else
        t << "Sound: no device open\n";
    const auto [avg, peak] = live.takeLoad();
    t << "Engine: " << settings.get ("engine").toString() << ", load " << juce::roundToInt (avg * 100) << "% (peak " << juce::roundToInt (peak * 100) << "%), " << live.underruns() << " gaps\n";
    return t;
}

void MainComponent::checkForUpdates (bool asked)
{
    if (asked)
        toast.show ("Checking for updates...");
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, asked]
    {
        juce::String version;
        const auto result = io::latestVersion (version);
        juce::MessageManager::callAsync ([self, asked, version, result]
        {
            if (self == nullptr)
                return;
            if (result.wasOk() && io::newerVersion (version, BB_VERSION_STRING))
                self->toast.show ("Beatbench " + version + " is out (you have " BB_VERSION_STRING ").", [] { juce::URL (io::releasesPage).launchInDefaultBrowser(); }, "Get it");
            else if (asked)
                self->toast.show (result.failed() ? result.getErrorMessage() : juce::String ("You have the newest version (" BB_VERSION_STRING ")."));
        });
    });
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
