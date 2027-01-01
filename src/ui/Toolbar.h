#pragma once

#include "ui/Widgets.h"

#include <map>

// The web app's toolbar (index.html <header id="top">, style.css #top): logo, hint LCD, transport
// (Pat/Song, play, stop, tempo, position, metronome, sidechain), master knob and meter, window
// buttons, undo/redo, Project, Export, Settings, Help. The hint LCD shows the hint (data-h) of
// whatever the mouse is over.
namespace bb::ui
{
class Toolbar final : public juce::Component
{
public:
    Toolbar();
    ~Toolbar() override;

    // Actions the app wires up (window ids as index.html's data-open: list, rack, roll, mix, voc,
    // smp, browser, assist, sc).
    std::function<void()> onPlay, onStop, onSettings, onHelp, onProject, onExport, onUndo, onRedo, onMetronome, onRecord, onMidi;
    void setRecording (bool on);
    void flashMidi (const juce::String& tooltip); // a note came in (the MIDI activity light)
    std::function<void (const juce::String& window, bool pin)> onWindowButton;
    std::function<void (double)> onTempo, onMaster;
    std::function<void (bool)> onMode;

    void setPlaying (bool playing);
    void setPosition (const juce::String& barBeatStep) { position.setText (barBeatStep); }
    void setBpm (double bpm) { tempo.setBpm (bpm); }
    void setMeter (float left, float right) { meter.setLevels (left, right); }
    void setPinned (const juce::String& window, bool pinned);
    void setActive (const juce::String& window, bool open); // .act: the button of an open window is lit
    // The toolbar wraps onto a second row when it is narrower than one row needs (#top flex-wrap).
    int heightForWidth (int width) const { return width < oneRowWidth() ? 92 : 50; }
    // empty: the front window's guide (shell.js hintDefault)
    void setHint (const juce::String& text) { hint.setText (text.isNotEmpty() ? text : defaultHint ? defaultHint() : juce::String ("Beatbench: press Space to play")); }
    std::function<juce::String()> defaultHint;
    const juce::String& hintText() const noexcept { return hint.getText(); }
    void setHintsFromMouse (bool on) { hintsFromMouse = on; } // the "tips" setting: the hint LCD follows the mouse
    void setKnobOptions (int dragSensitivity, bool wheel);   // "knob" and "wheelKnobs"
    void setClockDisplay (bool clock) { position.setText (clock ? "0:00" : "1:1:1"); }
    void setSongMode (bool song) { songMode = song; mode.setSong (song); }
    juce::Slider& masterForTest() { return master; }
    void setMaster (double v) { master.setValue (v, juce::dontSendNotification); }
    void toggleMode() { songMode = ! songMode; mode.setSong (songMode); if (onMode) onMode (songMode); }

    void tagGuides(); // the guide ids of its controls (tours, the assistant)

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showHintFor (const juce::MouseEvent&);
    struct HintWatcher final : juce::MouseListener
    {
        Toolbar& owner;
        explicit HintWatcher (Toolbar& t) : owner (t) {}
        void mouseMove (const juce::MouseEvent& e) override { owner.showHintFor (e); }
    } hintWatcher { *this };
    IconButton& button (const juce::String& key, const juce::String& hintText, const juce::String& label = {});
    int oneRowWidth() const;

    bool hintsFromMouse = true, songMode = false;
    Logo logo;
    Lcd hint, position;
    TempoLcd tempo;
    ModeSwitch mode;
    Knob master { 0.0, 1.2, 0.85, "Master volume" };
    StereoMeter meter;
    std::map<juce::String, std::unique_ptr<IconButton>> buttons;
    juce::StringArray transportKeys { "play", "stop" }, transportAfterKeys { "metro", "ascBtn" };
    juce::StringArray windowKeys { "list", "rack", "roll", "mix", "voc", "smp", "graph", "browser", "assist" };
    juce::StringArray endKeys { "undo", "redo", "projBtn", "expBtn", "setBtn", "helpBtn" };
};
} // namespace bb::ui
