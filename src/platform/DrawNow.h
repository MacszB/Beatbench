#pragma once

namespace bb::platform
{
// The window's changed parts go to the next picture of the screen, without waiting until no message is left for it.
void drawNow (void* nativeWindow);
}
