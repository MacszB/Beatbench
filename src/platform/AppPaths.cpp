#include "platform/AppPaths.h"

namespace bb::platform
{
juce::File getAppDataDir()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("BeatbenchNative");
    if (! dir.isDirectory())
        dir.createDirectory();
    return dir;
}

juce::File getLocalDataDir() { return juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("BeatbenchNative"); }

juce::File getAppDataFile (const juce::String& relativePath)
{
    return getAppDataDir().getChildFile (relativePath);
}
} // namespace bb::platform
