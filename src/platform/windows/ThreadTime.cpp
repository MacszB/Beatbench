#include "platform/ThreadTime.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace bb::platform
{
double threadCpuMs()
{
    FILETIME made {}, ended {}, kernel {}, user {};
    if (! GetThreadTimes (GetCurrentThread(), &made, &ended, &kernel, &user))
        return 0;
    const auto ms = [] (FILETIME t) { return static_cast<double> ((static_cast<unsigned long long> (t.dwHighDateTime) << 32) | t.dwLowDateTime) / 1e4; };
    return ms (kernel) + ms (user);
}
} // namespace bb::platform
