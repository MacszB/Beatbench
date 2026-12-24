#include "platform/SaveLater.h"

#include "model/JsValue.h"
#include "model/Project.h"
#include "model/ProjectStore.h"
#include "sidechain/Autopilot.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <share.h>

using namespace bb;

namespace
{
double msFor (const std::function<void()>& f)
{
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    f();
    return juce::Time::getMillisecondCounterHiRes() - t0;
}
} // namespace

TEST_CASE ("Saves in the background: a file another program has open doesn't hold up the window", "[platform]")
{
    const juce::TemporaryFile temp (".json");
    const auto file = temp.getFile();
    REQUIRE (file.replaceWithText ("0"));
    {
        // as an antivirus or the search indexer would, for a moment
        // (most programs that read a file don't let others replace it meanwhile)
        std::unique_ptr<FILE, int (*) (FILE*)> reader (_wfsopen (file.getFullPathName().toWideCharPointer(), L"rb", _SH_DENYWR), std::fclose);
        REQUIRE (reader != nullptr);
        const double before = msFor ([&] { file.replaceWithText ("the old way"); }); // what every window switch could cost
        CHECK (before > 300);
        const double now = msFor ([&] { for (int i = 1; i <= 50; ++i) platform::saveLater (file, juce::String (i)); });
        INFO ("the old way: " << before << " ms; 50 saves now: " << now << " ms");
        CHECK (now < 50);
        juce::Thread::sleep (150);
        reader.reset(); // it lets go
    }
    platform::finishSaves();
    CHECK (file.loadFileAsString() == "50"); // the newest, once the file was free
}

TEST_CASE ("Saves in the background: other work waits its turn, and the newest of the same kind wins", "[platform]")
{
    juce::StringArray did;
    platform::saveLater (juce::String ("first"), [&did] { juce::Thread::sleep (60); did.add ("first"); });
    for (int i = 0; i < 5; ++i)
        platform::saveLater (juce::String ("backup"), [&did, i] { did.add ("backup " + juce::String (i)); });
    platform::finishSaves();
    CHECK (did[0] == "first");
    CHECK (did[did.size() - 1] == "backup 4");
    CHECK (did.size() <= 3);
}

// Where a second could go (hidden): BB_HANG_PROJECT=<project json>
TEST_CASE ("How long the window's own work takes", "[.hang]")
{
    const auto show = [] (const char* what, int n, const std::function<void()>& f)
    {
        std::vector<double> ms;
        for (int i = 0; i < n; ++i)
            ms.push_back (msFor (f));
        std::sort (ms.begin(), ms.end());
        std::printf ("%-34s usually %8.1f ms, longest %8.1f ms (%d times)\n", what, ms[ms.size() / 2], ms.back(), n);
    };
    const juce::File given (juce::SystemStats::getEnvironmentVariable ("BB_HANG_PROJECT", {}));
    const auto text = given.loadFileAsString();
    juce::String json;
    model::ProjectFile pf;
    REQUIRE (model::loadProjectText (given, json).wasOk());
    REQUIRE (model::readProjectText (json, pf).wasOk());
    const juce::TemporaryFile temp (".json");
    temp.getFile().replaceWithText (text);
    show ("save", 400, [&] { temp.getFile().replaceWithText (text); });
    show ("project to text", 20, [&] { model::projectToJson (pf.project); });
    const auto folder = juce::File::createTempFile ("backups");
    int n = 0;
    show ("backup", 20, [&] { model::Backups (folder).add (text + juce::String::repeatedString (" ", ++n), 10, false); });
    folder.deleteRecursively();
    const auto sig = sidechain::signature (pf.project);
    std::printf ("autopilot is %s in this project\n", sig.isEmpty() ? "off" : "on");
    auto p = pf.project;
    show ("autopilot, first time", 1, [&] { sidechain::run (p); });
    show ("autopilot, again", 5, [&] { sidechain::run (p); });
}
