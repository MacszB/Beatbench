#pragma once

#include <cstddef>

// Data built into the program file (a Windows RCDATA resource), read where it lies. For large files, which would
// compile slowly as source code (juce_add_binary_data).
namespace bb::platform
{
struct Embedded
{
    const void* data = nullptr;
    size_t size = 0;
};
Embedded embedded (const char* name); // null data when the program has no such resource
}
