#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <timeapi.h>
 #pragma comment (lib, "winmm.lib")
#endif

#include "app/MainWindow.h"
#include "app/StartupMarks.h"
#include "platform/CrashDump.h"
#include "ui/Theme.h"

namespace bb
{
class BeatbenchApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Beatbench"; }
    const juce::String getApplicationVersion() override { return BB_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override
    {
        // one Beatbench at a time, except the self-tests: they run beside yours and never touch its window
        for (auto& arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
            if (arg.endsWith ("-selftest"))
                return true;
        return false;
    }

    void initialise (const juce::String&) override
    {
        bb::app::startupMark ("initialise");
       #if JUCE_WINDOWS
        timeBeginPeriod (1); // 1 ms timer precision while Beatbench runs (Windows' default 15.6 ms makes audio waits late)
       #endif
        // a crash leaves its stack in %TEMP%\beatbench-crash.txt (function names where symbols are there)
        // and a minidump beside it (beatbench-crash.dmp) for reading with the build's symbols
        juce::SystemStats::setApplicationCrashHandler ([] (void* exceptionPointers)
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
            dir.getChildFile ("beatbench-crash.txt")
                .replaceWithText (juce::Time::getCurrentTime().toString (true, true) + " (Beatbench " BB_VERSION_STRING ")\n" + juce::SystemStats::getStackBacktrace());
            platform::writeCrashDump (exceptionPointers, dir.getChildFile ("beatbench-crash.dmp"));
        });
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        bb::app::startupMark ("window");
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
        bb::app::startupMark ("window made");
    }

    void shutdown() override
    {
       #if JUCE_WINDOWS
        timeEndPeriod (1);
       #endif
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
