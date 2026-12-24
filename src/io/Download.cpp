#include "io/Download.h"

#include <juce_cryptography/juce_cryptography.h>

namespace bb::io
{
namespace
{
// (reads as nothing once it should stop)
class Stoppable final : public juce::InputStream
{
public:
    Stoppable (juce::InputStream& s, const std::atomic<bool>& st) : in (s), stop (st) {}
    juce::int64 getTotalLength() override { return in.getTotalLength(); }
    bool isExhausted() override { return stop || in.isExhausted(); }
    int read (void* d, int n) override { return stop ? 0 : in.read (d, n); }
    juce::int64 getPosition() override { return in.getPosition(); }
    bool setPosition (juce::int64 p) override { return in.setPosition (p); }

private:
    juce::InputStream& in;
    const std::atomic<bool>& stop;
};
} // namespace

juce::String sha256Of (const juce::File& f, const std::atomic<bool>& stop)
{
    juce::FileInputStream in (f);
    if (! in.openedOk())
        return {};
    juce::BufferedInputStream buffered (in, 1 << 20);
    Stoppable s (buffered, stop);
    const auto hash = juce::SHA256 (s).toHexString();
    return stop ? juce::String() : hash;
}

juce::Result download (const FileOffer& offer, const juce::File& target, const std::atomic<bool>& stop, const std::function<void (double, bool)>& progress)
{
    const auto stopped = [] { return juce::Result::fail ("Stopped."); };
    if (! offer.url.startsWith ("https://") || offer.sha256.length() != 64 || offer.bytes <= 0)
        return juce::Result::fail ("That file can't be downloaded safely.");
    if (const auto r = target.getParentDirectory().createDirectory(); r.failed())
        return r;
    const auto part = target.getSiblingFile (target.getFileName() + ".part");
    if (part.getSize() > offer.bytes)
        part.deleteFile();
    if (const auto left = offer.bytes - part.getSize(); target.getParentDirectory().getBytesFreeOnVolume() < left + (juce::int64 (200) << 20))
        return juce::Result::fail ("There isn't enough free space on the disk: it needs " + juce::File::descriptionOfSizeInBytes (left) + ".");
    // a few tries: each goes on from what is there
    for (int tries = 0; part.getSize() < offer.bytes;)
    {
        const auto from = part.getSize();
        juce::WebInputStream s (juce::URL (offer.url), false);
        s.withExtraHeaders ("User-Agent: Beatbench" + (from > 0 ? "\r\nRange: bytes=" + juce::String (from) + "-" : juce::String())).withConnectionTimeout (20000).withNumRedirectsToFollow (8);
        const bool connected = s.connect (nullptr);
        if (stop)
            return stopped();
        const int code = connected ? s.getStatusCode() : 0;
        if (code == 200 || code == 206)
        {
            if (code == 200 && from > 0) // (it starts over)
                part.deleteFile();
            juce::FileOutputStream out (part, 1 << 18);
            if (! out.openedOk())
                return juce::Result::fail ("The download can't be saved in " + part.getParentDirectory().getFullPathName() + ".");
            out.setPosition (part.getSize());
            juce::HeapBlock<char> block (1 << 16);
            while (! stop)
            {
                const int n = s.read (block, 1 << 16);
                if (n <= 0)
                    break;
                if (out.getPosition() + n > offer.bytes)
                    return part.deleteFile(), juce::Result::fail ("The file at the other end isn't the expected one, so it wasn't used.");
                if (! out.write (block, static_cast<size_t> (n)))
                    return juce::Result::fail ("The download can't be saved: is the disk full?");
                progress (static_cast<double> (out.getPosition()) / static_cast<double> (offer.bytes), false);
            }
        }
        else if (code >= 400 && code < 500 && code != 408 && code != 429)
            return juce::Result::fail ("The file isn't there any more (" + juce::String (code) + "). A newer Beatbench may know its new place.");
        if (stop)
            return stopped();
        if (part.getSize() > from)
            tries = 0;
        else if (++tries >= 4)
            return juce::Result::fail ("The download stopped. Check your internet connection and try again: it goes on where it was.");
        else
            juce::Thread::sleep (500 * tries);
    }
    progress (1, true);
    const auto hash = sha256Of (part, stop);
    if (stop)
        return stopped();
    if (hash != offer.sha256.toLowerCase())
        return part.deleteFile(), juce::Result::fail ("The file didn't arrive as expected, so it was thrown away. Please try again.");
    target.deleteFile();
    return part.moveFileTo (target) ? juce::Result::ok() : juce::Result::fail ("The downloaded file couldn't be put in its place.");
}
} // namespace bb::io
