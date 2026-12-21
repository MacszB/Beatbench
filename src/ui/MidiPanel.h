#pragma once

#include "midi/LiveMidiInput.h"
#include "ui/Theme.h"

#include <functional>

// Settings > MIDI (plan: Live MIDI input and routing): the input devices with on/off switches and
// activity lights; the routes table (Input, MIDI channel, Keys, Transpose, Velocity, Target) with
// add, duplicate, delete and Learn split; quantize for recording; Panic. A full-window overlay.
namespace bb::ui
{
class MidiPanel final : public juce::Component, private juce::Timer
{
public:
    MidiPanel();
    ~MidiPanel() override;
    void open (const std::vector<midi::LiveMidiInput::Device>& devices, const juce::var& project, double recQuantize);
    void refresh (const std::vector<midi::LiveMidiInput::Device>& devices, const juce::var& project);
    void noteSeen (const juce::String& deviceId); // activity, and Learn split's two keys
    void learnNote (int note);
    bool learning() const noexcept { return learnRoute >= 0; }

    std::function<void (const std::vector<midi::Route>&)> onRoutes;     // an undoable change
    std::function<void (const juce::StringArray& disabled)> onDevices;  // the switches
    std::function<void (double steps)> onQuantize;
    std::function<void()> onPanic, onClose;
    // MIDI learn's mappings (right-click a control and choose MIDI learn to add one)
    struct MappingRow
    {
        juce::String text, mode;
        bool button = false;
    };
    void setMappings (std::vector<MappingRow> newMaps);
    std::function<void (int index)> onForgetMapping;
    std::function<void (int index, const juce::String& mode)> onMappingMode;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    class RouteRow;
    class DeviceRow;
    void timerCallback() override;
    void rebuild();
    juce::Rectangle<int> box() const;
    void changed();

    std::vector<midi::LiveMidiInput::Device> devices;
    juce::var S;
    std::vector<midi::Route> routes;
    std::map<juce::String, double> lit; // device id -> when it last played
    int learnRoute = -1, learnFirst = -1;

    juce::Viewport view;
    juce::Component content;
    std::vector<std::unique_ptr<juce::Component>> rows;
    juce::TextButton addRoute { "+ Add a route" }, panic { "Panic: all notes off" }, close { "Done" };
    juce::ComboBox quant;
    juce::Label inputsHead, routesHead, recHead, noInputs, mapsHead, noMaps;
    std::vector<MappingRow> maps;
    std::vector<std::unique_ptr<juce::Component>> mapRows;
    juce::OwnedArray<juce::Label> cols;
};
} // namespace bb::ui
