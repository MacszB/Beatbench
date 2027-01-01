#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "vocals/Feedback.h"
#include "ui/AiVocalWindow.h"
#include "engine/LinkedPlugins.h"
#include "model/EffectPlaces.h"
#include "ui/EffectPlacesPanel.h"
#include "ui/GraphView.h"
#include "ui/FinishWindow.h"
#include "ui/FreePluginsWindow.h"
#include "ui/ViewportPan.h"
#include "app/SoundAbPanel.h"
#include "app/StutterWatch.h"
#include "engine/AudioEngine.h"
#include "engine/LivePlayer.h"
#include "ui/AssistantDock.h"
#include "ui/AssistantSettings.h"
#include "ui/Guide.h"
#include "ui/LessonPanel.h"
#include "midi/MidiLearn.h"
#include "ui/PlaylistWindow.h"
#include "model/ProjectState.h"
#include "model/Settings.h"
#include "ui/Browser.h"
#include "ui/ChannelRack.h"
#include "ui/PianoRoll.h"
#include "ui/Playlist.h"
#include "ui/MixerView.h"
#include "sidechain/Autopilot.h"
#include "ui/SidechainView.h"
#include "plugins/PluginScan.h"
#include "ui/VocalView.h"
#include "ui/SamplerView.h"
#include "ui/MidiImportDialog.h"
#include "ui/MidiPanel.h"
#include "midi/LiveMidiInput.h"
#include "model/ProjectStore.h"
#include "model/SoundLibrary.h"
#include "ui/SettingsPanel.h"
#include "ui/Toolbar.h"
#include "ui/Workspace.h"

#include <memory>

namespace bb
{
// The debug view (Help > Debug): device info, Audio settings, the test tone, a peak meter and
// the sound A/B panel. It lives in its own window.
class DebugView final : public juce::Component
{
public:
    explicit DebugView (AudioEngine& engine);
    std::function<void()> onAudioSettings;
    void setDeviceText (const juce::String& t) { deviceLabel.setText (t, juce::dontSendNotification); }
    void setMeter (float level) { meterLevel = level; repaint (meterArea); }
    SoundAbPanel& ab() { return *abPanel; }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    AudioEngine& engine;
    juce::Label deviceLabel;
    juce::TextButton settingsButton { "Audio settings..." };
    juce::ToggleButton toneButton { "Play 440 Hz test tone (-12 dBFS)" };
    float meterLevel = 0.0f;
    juce::Rectangle<int> meterArea;
    std::unique_ptr<SoundAbPanel> abPanel;
};

// The app's main view: the toolbar over the workspace of floating windows (plan "Native UI").
class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropContainer, // sounds and patterns dragged from the browser
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override { ui::FrameStats::end ("frame"); }
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override { return handleKey (key); }
    void parentHierarchyChanged() override;

private:
    void initialiseAudio();
    void showDebug();
    void showHelpMenu();
    void windowButton (const juce::String& id, bool pin);
    void updatePinDots();
    void setSidePanels (bool browserOn, bool assistantOn);
    void saveUiState() const;
    void previewSound (const juce::String& id, std::optional<double> pitch = {});
    // samples (samples.js): preview, add as a sampler channel, import into My sounds
    void previewSample (const juce::String& sid);
    void auditionSampler (const juce::var& channel, std::optional<double> pitch = {});
    void addSampler (const juce::String& sid, const juce::String& name, std::optional<int> root = {}, bool quiet = false);
    // samples.js autoRoot (Settings > Samples, "Find the note of new samplers"): the sample's note, found
    // off the message thread, becomes the channel's root when it is heard clearly
    void autoRoot (const juce::String& channelId);
    // B.useLibItem: a sound from My sounds onto a channel (it becomes a sampler; notes and mix stay)
    void useLibItem (const juce::String& itemId, const juce::String& channelId);
    void dropLibItems (const juce::StringArray& itemIds, const juce::String& channelId); // the first onto it, the rest as samplers
    void bounceSoundInto (const juce::String& soundId, const juce::String& channelId);   // sampler.js bounceInto
    void importFiles (const juce::Array<juce::File>& files, const juce::String& folder, bool addChannels, const juce::String& intoChannel = {});
    void chooseImport (const juce::String& folder);
    // Beatbattles (model/Battle.h): kits from beat-battle.net, here until the battle is finished
    void startBattle (bool openSite);
    void finishBattle();
    void chooseKit();
    void importKit (const juce::Array<juce::File>& files); // ZIPs and single sounds; starts a battle if none is on
    void addBattleSounds (const juce::StringArray& ids);   // each as a sampler channel, one undo step
    void keepBattleSounds (const juce::StringArray& ids);  // into My sounds
    void lookForKits();                                    // new downloads, while a battle is on
    void clearOldBattles();                                // samples of finished battles nothing uses
    const model::SoundLibrary::Item* libItem (const juce::String& id) const; // in My sounds or the battle's
    juce::File downloads;
    double nextLook = 0;
    bool looking = false;
    void backUpLibrary();
    void restoreLibrary();
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    bool onAssistant (juce::Point<int> pt) const;
    // samples.js bounceSound: one of Beatbench's own sounds rendered into a sample (in My sounds,
    // Sampled from Beatbench); returns its sid and root
    std::optional<std::pair<juce::String, int>> bounceSound (const juce::String& type, double tone, const juce::String& name);
    void bounceInto (const juce::String& channelId);   // the sampler window's "Sample a Beatbench sound"
    void sampleChannel (const juce::String& channelId); // the rack's "Sample this sound"
    void showSettings();
    void undo (bool redo);
    void togglePlay();
    void showProjectMenu();
    void newProject(); // an empty one; one undo brings the old one back
    void saveProject (bool askForFile);
    void openProject (const juce::File& file);
    void autosaveNow();
    // autosave (core.js B.save) and automatic backups (shell.js B.backup); off in the self-tests
    bool persist = true;
    bool audioStarted = false;
    void startAudio(); // the device, once the window is up
    juce::File projectFile; // the .bbz this project was opened from or saved to
    // the window's title: the project's name, and * while it differs from what was last saved to its file
    bool modified = false;
    juce::int64 savedHash = 0;
    int titleTick = 0;
    juce::String shownTitle;
    juce::int64 projectHash() const;
    void markSaved();
    void updateTitle();
    double autosaveDue = 0, lastBackup = 0;
    void showExportMenu();
    void exportAudio (const juce::String& what, const juce::String& format);
    // format: wav, flac or mp3; returns an error or an empty string
    static juce::String renderToFile (const juce::var& project, const juce::String& what, const juce::String& format, double sampleRate, bool tail, int kbps, const juce::File& file, double* seconds = nullptr,
                                      std::shared_ptr<const engine::PluginVoices> plugins = {}, std::shared_ptr<const engine::FxChains> fx = {});
    std::unique_ptr<juce::FileChooser> chooser;
    void edit (const std::function<void (juce::var&)>& change, bool gesture = false); // one undoable change
    bool handleKey (const juce::KeyPress&);
    // The keyboard map listens on the top-level window, so it gets every key that no text field takes,
    // even when nothing has keyboard focus.
    struct Keys final : juce::KeyListener
    {
        MainComponent& owner;
        explicit Keys (MainComponent& o) : owner (o) {}
        bool keyPressed (const juce::KeyPress& k, juce::Component*) override { return owner.handleKey (k); }
    } keyListener { *this };
    juce::Component::SafePointer<juce::Component> keyTarget;
    // A click on anything that takes no typing (a window, the rack, a button) gives keyboard focus back
    // to the main view, so a text box clicked earlier does not keep the shortcuts (Ctrl+Z, L, Space).
    struct FocusReturn final : juce::MouseListener
    {
        MainComponent& owner;
        explicit FocusReturn (MainComponent& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (dynamic_cast<juce::TextEditor*> (e.eventComponent) == nullptr && ! e.eventComponent->getWantsKeyboardFocus())
                owner.grabKeyboardFocus();
        }
    } focusReturn { *this };
    void applySetting (const juce::String& key);
    void saveDeviceState();
    void showAudioSettings();
    void updateDeviceLabel();

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    // the playheads move with the screen (not 30 times a second): the step heard, smoothed between audio blocks
    void onScreen();
    void movePlayheadsSmoothly();
    void movePlayheads();
    double heardStep() const { return smoothAt > 0 && live.isPlaying() ? smoothStep : live.currentStep(); }
    double smoothStep = 0, smoothAt = 0;
    std::unique_ptr<juce::VBlankAttachment> screen;

    juce::AudioDeviceManager deviceManager;
    AudioEngine engine;

    float meterLevel = 0.0f;
    ui::Toolbar toolbar;
    ui::Workspace workspace;
    ui::Browser browser;
    bool showBrowser = true, showAssistant = true;
    engine::LivePlayer live;
    model::ProjectState state; // the open project (the demo song at first, as the web app) and its undo
    juce::SharedResourcePointer<assistant::OfflineAiHome> offlineAi;
    ui::AssistantDock assistant { state }; // after state: it keeps a reference to it
    ui::SoundPicker soundPicker;
    ui::TourOverlay tour;
    ui::LessonPanel lessonPanel { state }; // the tutorial's card
    void lesson (const juce::String& genre); // a genre, "" to pick one, "continue" or "stop"
    void wireAssistant();
    model::Settings settings;
    ui::SettingsPanel settingsPanel { settings };
    ui::Toast toast;
    bool volumeHinted = false; // the volume held now was already explained
    ui::ChannelRack rack { state };
    ui::PianoRoll roll { state };
    ui::Playlist playlist { state };
    ui::PlaylistWindow playlistWindow { state, playlist, settings };
    ui::MixerView mixerView { state };
    ui::MixerScroll mixerScroll { mixerView };
    ui::SidechainView sidechainView { state, settings };
    ui::GraphHost graphHost(); // what the Graph window needs from the app
    ui::GraphView graphView { graphHost() };
    const AudioEngine::Clip* graphClip = nullptr;
    ui::VocalView vocalView { state };
    // vocals.js record / addTake
    void toggleVocalRecord (const juce::String& channelId);
    // A microphone on another device (settings recInput: a Windows input such as a headset on the PC)
    // while playback stays on the audio device. Open while the Vocals window shows or a take records.
    struct MicCallback final : juce::AudioIODeviceCallback
    {
        explicit MicCallback (AudioEngine& e) : engine (e) {}
        void audioDeviceIOCallbackWithContext (const float* const* in, int nIn, float* const* out, int nOut, int n, const juce::AudioIODeviceCallbackContext&) override
        {
            engine.pushInput (in, nIn, n);
            for (int c = 0; c < nOut; ++c)
                if (out[c] != nullptr)
                    juce::FloatVectorOperations::clear (out[c], n);
        }
        void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
        void audioDeviceStopped() override {}
        AudioEngine& engine;
    };
    juce::StringArray micNames();      // the Windows inputs
    void updateMic();                  // opens or closes the mic to match the setting and the window
    juce::String openMic (const juce::String& name); // an error, or empty
    void closeMic();
    std::unique_ptr<juce::AudioIODeviceType> wasapi;
    std::unique_ptr<juce::AudioIODevice> mic;
    MicCallback micCallback { engine };
    juce::String micError;
    static std::vector<float> pickInput (const std::vector<float>& in1, const std::vector<float>& in2, int& chosen); // chosen: 1, 2, or 0 = both
    juce::String addTake (std::vector<float> raw, double sr, const juce::String& channelId, std::vector<float> pre, const juce::String& name, std::vector<float> right = {});
    // input: an audio track's ("1", "2", "stereo"); empty for a vocal track (the input with the voice is picked)
    struct VocalRec { juce::String channel, input; std::vector<float> pre, pre2, raw, raw2; bool counting = false; double startMs = 0, countMs = 0; } vrec;
    juce::String armedTrack() const; // the armed audio track, or ""
    void syncArm();                  // its input to the live player (heard through its strip)
    bool vocalRecording = false;
    int debugTick = 0;
    app::StutterWatch stutter; // playback gaps: what to do about them
    juce::String reportText(); // Help, Report a problem: the form with this computer's details filled in
    void checkForUpdates (bool asked);
    juce::String playingTake;                    // the take its play button started
    const AudioEngine::Clip* playingTakeClip = nullptr;
    const AudioEngine::Clip* previewClip = nullptr; // the browser's sound that plays (never read, only compared)
    void stopPreview();
    ui::ViewportPan viewportPan; // middle-drag pans any scrolling panel
    vocals::FeedbackWatch feedbackWatch; // a howl while recording (the mic hearing the speakers)
    bool feedbackSaid = false;
    int feedbackTick = 0;
    void watchFeedback();
    void runAutopilot();
    juce::String autopilotSig;
    int autopilotWait = -1, autopilotTick = 0, autopilotRuns = 0;
    void autopilotHeard (const juce::var& heard, const sidechain::AutopilotResult& r);
    std::shared_ptr<std::atomic<bool>> autopilotStop; // of the listening under way (none: null)
    // (last: it ends before anything else goes)
    juce::ThreadPool autopilotPool { juce::ThreadPoolOptions{}.withThreadName ("Autopilot").withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
    model::SoundLibrary library;
    model::Battle battle; // Beatbattles: the sounds of the battle that is on
    // VST3 plug-ins (Phase 9): what was found, and the scan running in the background
    std::shared_ptr<plugins::Catalog> pluginCatalog;
    std::atomic<bool> pluginScanning { false };
    juce::String pluginScanStatus;
    void scanPlugins (bool full);
    std::unique_ptr<ui::PluginInstaller> pluginInstaller; // the free plug-ins Beatbench installs itself
    ui::FreePluginsHost freePluginsHost();
    void aiVocal (const ui::AiVocalAsk& ask = {}); // typed words, said or sung by a voice (ui/AiVocalWindow)
    void finishSong (const ui::FinishAsk& ask = {}); // balance and master the song (ui/FinishWindow)
    void freePlugins (const juce::String& set = {}, const juce::String& search = {});
    juce::StringArray pluginFolders() const;
    // the channels' VST3 instruments: made on the message thread, kept in step with the project
    juce::VST3PluginFormat vst3;
    engine::PluginVoices pluginVoices;                      // channel id -> its instance
    std::map<juce::String, juce::String> pluginKeyOf;       // channel id -> what it was made from
    std::vector<std::pair<double, std::shared_ptr<engine::PluginVoice>>> retiredPlugins; // freed here later
    double pluginRate = 0;
    void syncPlugins();
    void syncPluginStates();                                // each plug-in's state into the project (before saving)
    void addPluginChannel (const juce::String& pluginId);
    // the mixer's effect slots: slot uid -> its instance; the strips' chains handed to the live player
    std::map<juce::String, std::shared_ptr<engine::PluginFx>> fxSlots;
    std::vector<std::pair<double, std::shared_ptr<engine::PluginFx>>> retiredFx;
    juce::String fxSignature;
    void syncFx (bool rateChanged);
    std::unique_ptr<juce::AudioPluginInstance> makePlugin (const juce::var& slotOrPlug, double sampleRate, juce::String& err, bool offline = false);
    // fresh instances of every plug-in in the project for an offline render (export) at this rate
    std::pair<std::shared_ptr<const engine::PluginVoices>, std::shared_ptr<const engine::FxChains>> makeRenderPlugins (double sampleRate);
    // plug-in effects, each in one or more places: a strip is a channel id or "master"
    void addEffect (const juce::String& strip, const juce::String& pluginId);
    void askEffectPlaces (const juce::String& pluginId, const juce::String& channel, juce::Rectangle<int> near); // a new one: what should it affect?
    void changeEffectPlaces (const juce::String& uid, juce::Rectangle<int> near);
    void showEffectWindow (const juce::String& uid);
    void linkEffects();
    void giveOwnMix (const juce::String& channelId, bool own); // in the open pattern
    void refreshPluginWindows();
    ui::EffectPlacesAsk scopeQuestion (const juce::String& channel, const juce::String& patternId, const juce::StringArray& on) const;
    juce::String setEffectScope (const juce::String& uid, model::EffectScope scope, const juce::StringArray& channels, bool linked, const juce::String& pattern = {});
    void removeEffect (const juce::String& strip, const juce::String& uid);
    void addEffectMenu (const juce::String& strip, juce::Rectangle<int> near);
    juce::String stripName (const juce::String& strip) const;
    engine::LinkedPlugins linkedFx; // the ones set alike
    juce::String linkSignature;
    void effectMenu (const juce::String& strip, const juce::String& uid, juce::Rectangle<int> near);
    // plug-in parameters: a menu of them (in groups), a lane for one, MIDI learn for one
    static void paramMenu (juce::PopupMenu& into, juce::AudioProcessor& p, const std::function<void (int index, const juce::String& name, float value)>& pick);
    void addPluginLane (const juce::String& strip, const juce::String& slot, int index, const juce::String& name, float value);
    void learnPluginParam (const juce::String& strip, const juce::String& slot, int index, const juce::String& name);
    juce::AudioProcessor* pluginFor (const juce::String& strip, const juce::String& slot); // strip: a channel id or "g"
    void showPluginWindow (const juce::String& channelId);
    std::map<juce::String, std::unique_ptr<juce::DocumentWindow>> pluginWindows;
    ui::SamplerView samplerView { state, library };
    ui::MidiImportDialog midiDialog;
    std::atomic<int> partListen { 0 }; // the import window's Listen: which render is current
    std::shared_ptr<std::atomic<int>> partListenAlive = std::make_shared<std::atomic<int>> (0); // the same, for the render thread (outlives this)
    // live MIDI input, its settings window, and recording what is played into the channels it plays
    midi::LiveMidiInput liveMidi { live };
    ui::MidiPanel midiPanel;
    struct RecNote
    {
        juce::String channel;
        int note = 60;
        double velocity = .8, start = 0, end = -1;
        juce::uint32 key = 0;
    };
    bool recording = false, countingIn = false; // MIDI Record, and its count-in before the song starts
    // the count-in (vocals.js record / Record): its length in ms (0 when the Count-in switch is off), and
    // its clicks (A.clickAt), starting late by the render-ahead so the song comes in on the next beat
    double countInMs() const;
    void playCountIn();
    void updateMonitorFx(); // the recording track's voice effects on what you hear of yourself (monitorFx)
    std::vector<RecNote> take;
    juce::StringArray lastMidiDevices;
    void drainMidi();
    // MIDI learn (plan: Live MIDI input and routing > MIDI learn)
    std::vector<midi::Mapping> midiMaps;
    juce::String learnTarget;
    double lastMidiMove = 0;
    void loadMidiMaps();
    void saveMidiMaps();
    void handleControls (const std::vector<midi::LiveMidiInput::Control>& controls);
    void midiLearnMenu (const juce::String& target);
    struct LearnClicks final : juce::MouseListener
    {
        MainComponent& owner;
        explicit LearnClicks (MainComponent& m) : owner (m) {}
        void mouseDown (const juce::MouseEvent& e) override;
    } learnClicks { *this };
    void toggleRecord();
    void commitTake();
    void applyAhead();
    void showMidiPanel();
    // B.openMidi: a MIDI file into the import window (channel mode: into one channel's notes)
    void openMidi (const juce::File& file, bool channelMode = false, std::optional<std::pair<double, int>> at = {});
    std::unique_ptr<juce::TooltipWindow> tooltips;
    DebugView debugView { engine };
    std::unique_ptr<juce::DocumentWindow> debugWindow;
    float selfTestPeak = 0.0f; // --ab-selftest: the loudest output while it plays

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace bb
