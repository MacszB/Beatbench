#include "platform/Resource.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace bb::platform
{
Embedded embedded (const char* name)
{
    if (const auto r = FindResourceA (nullptr, name, MAKEINTRESOURCEA (10))) // RT_RCDATA
        if (const auto h = LoadResource (nullptr, r))
            return { LockResource (h), SizeofResource (nullptr, r) };
    return {};
}
} // namespace bb::platform
