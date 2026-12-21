#pragma once

#include <juce_core/juce_core.h>

// A minidump of the crashed process (the stack of every thread, without the heap), for reading the
// crash with the build's symbols (Beatbench.pdb stays with the build; it isn't shipped).
namespace bb::platform
{
bool writeCrashDump (void* exceptionPointers, const juce::File& file);
}
