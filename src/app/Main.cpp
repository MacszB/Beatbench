#include <juce_gui_basics/juce_gui_basics.h>

#include "app/MainWindow.h"
#include "ui/Theme.h"

namespace bb
{
class BeatbenchApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Beatbench"; }
    const juce::String getApplicationVersion() override { return BB_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
        mainWindow.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (mainWindow != nullptr)
            mainWindow->toFront (true);
    }

private:
    ui::BeatbenchLookAndFeel lookAndFeel; // the web app's look for every component
    std::unique_ptr<MainWindow> mainWindow;
};
} // namespace bb

START_JUCE_APPLICATION (bb::BeatbenchApplication)
