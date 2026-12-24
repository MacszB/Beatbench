#pragma once

#include <juce_core/juce_core.h>

// Where the app keeps its own files (plan: Backbone architecture > Persistence).
// JUCE's special locations already resolve per platform (%APPDATA% on Windows),
// so this needs no Windows-specific implementation; Linux and Android get the
// right folder for free.
namespace bb::platform
{
// %APPDATA%\BeatbenchNative\ on Windows; created on first use.
juce::File getAppDataDir();

// A file inside the app data folder.
juce::File getAppDataFile (const juce::String& relativePath);

// For big files that needn't follow the user to other computers: %LOCALAPPDATA%\BeatbenchNative\ (made when used).
juce::File getLocalDataDir();

// The user's Downloads folder, wherever they have put it.
juce::File getDownloadsDir();
} // namespace bb::platform
