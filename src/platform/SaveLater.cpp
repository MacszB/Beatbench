#include "platform/SaveLater.h"

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace bb::platform
{
namespace
{
class Saver
{
public:
    ~Saver()
    {
        {
            const std::scoped_lock g (lock);
            ending = true;
        }
        wake.notify_all();
        if (thread.joinable())
            thread.join(); // (it writes what is left first)
    }
    void add (const juce::String& what, std::function<void()> job)
    {
        {
            const std::scoped_lock g (lock);
            bool waits = false;
            for (auto& w : waiting)
                if (w.first == what)
                {
                    w.second = std::move (job);
                    waits = true;
                    break;
                }
            if (! waits)
                waiting.emplace_back (what, std::move (job));
            if (! thread.joinable())
                thread = std::thread ([this] { run(); });
        }
        wake.notify_all();
    }
    void finish()
    {
        std::unique_lock g (lock);
        done.wait (g, [this] { return waiting.empty() && ! busy; });
    }

private:
    void run()
    {
        std::unique_lock g (lock);
        for (;;)
        {
            wake.wait (g, [this] { return ending || ! waiting.empty(); });
            if (waiting.empty())
                return;
            const auto job = std::move (waiting.front().second);
            waiting.erase (waiting.begin());
            busy = true;
            g.unlock();
            job();
            g.lock();
            busy = false;
            done.notify_all();
        }
    }
    std::mutex lock;
    std::condition_variable wake, done;
    std::vector<std::pair<juce::String, std::function<void()>>> waiting;
    std::thread thread;
    bool busy = false, ending = false;
};
Saver& saver()
{
    static Saver s;
    return s;
}
} // namespace

void saveLater (const juce::File& file, const juce::String& text)
{
    saver().add (file.getFullPathName(), [file, text]
    {
        for (int i = 0; i < 4; ++i) // (each tries for half a second)
            if (file.replaceWithText (text))
                return;
    });
}
void saveLater (const juce::String& what, std::function<void()> job) { saver().add (what, std::move (job)); }
void finishSaves() { saver().finish(); }
} // namespace bb::platform
