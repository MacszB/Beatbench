#include "platform/AppPaths.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

namespace bb::platform
{
juce::File getDownloadsDir()
{
    PWSTR path = nullptr;
    juce::File dir;
    if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_Downloads, KF_FLAG_DEFAULT, nullptr, &path)))
        dir = juce::File (juce::String (path));
    CoTaskMemFree (path);
    return dir;
}
} // namespace bb::platform
