// bb-plugin-scan <file.vst3>: loads one VST3 file, creates each plug-in in it, prepares it and runs a
// block, and prints what it found (XML). Beatbench runs it for each plug-in file, so a plug-in that
// crashes or hangs while loading ends only this process.
#include "plugins/PluginScan.h"

int main (int argc, char* argv[])
{
    if (argc < 2)
        return 2;
    juce::ScopedJuceInitialiser_GUI juce; // plug-ins expect a message thread: this one
    return bb::plugins::runScanHelper (juce::String::fromUTF8 (argv[1]));
}
