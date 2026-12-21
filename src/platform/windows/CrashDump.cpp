#include "platform/CrashDump.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>

#pragma comment(lib, "dbghelp.lib")

namespace bb::platform
{
bool writeCrashDump (void* exceptionPointers, const juce::File& file)
{
    const HANDLE h = CreateFileW (file.getFullPathName().toWideCharPointer(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    MINIDUMP_EXCEPTION_INFORMATION info {};
    info.ThreadId = GetCurrentThreadId();
    info.ExceptionPointers = static_cast<EXCEPTION_POINTERS*> (exceptionPointers);
    info.ClientPointers = FALSE;
    const BOOL ok = MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), h, static_cast<MINIDUMP_TYPE> (MiniDumpNormal | MiniDumpWithThreadInfo),
                                       exceptionPointers != nullptr ? &info : nullptr, nullptr, nullptr);
    CloseHandle (h);
    return ok != FALSE;
}
} // namespace bb::platform
