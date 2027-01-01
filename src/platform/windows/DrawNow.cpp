#include "platform/DrawNow.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace bb::platform
{
void drawNow (void* nativeWindow)
{
    if (nativeWindow != nullptr)
        UpdateWindow (static_cast<HWND> (nativeWindow)); // (nothing changed: it does nothing)
}
} // namespace bb::platform
