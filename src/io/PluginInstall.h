#pragma once

#include "io/Download.h"

// Installs an open-source VST3 plug-in from its project's own release file (a zip whose size and SHA-256 are in the
// library): only the Windows .vst3 in it is unpacked, into Beatbench's own folder within the user's VST3 folder.
namespace bb::io
{
juce::File pluginInstallFolder(); // %LOCALAPPDATA%\Programs\Common\VST3\Beatbench (every host looks in there)
// The 64-bit Windows plug-ins in the zip, unpacked into the folder (nothing else is). A plug-in that is already there
// is replaced. The files are only written, never run. installed: the .vst3 files or folders.
juce::Result unpackPlugins (const juce::File& zip, const juce::File& folder, juce::Array<juce::File>& installed);
// download, check, unpack; not on the message thread
juce::Result installPlugin (const FileOffer& offer, const juce::File& folder, const std::atomic<bool>& stop, const std::function<void (double, bool checking)>& progress, juce::Array<juce::File>& installed);
} // namespace bb::io
