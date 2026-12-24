#include "platform/HiddenProcess.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

#include <vector>

namespace bb::platform
{
namespace
{
class Process final : public HiddenProcess
{
public:
    Process (HANDLE p, HANDLE j) : process (p), job (j) {}
    ~Process() override
    {
        TerminateProcess (process, 0);
        WaitForSingleObject (process, 3000);
        CloseHandle (process);
        CloseHandle (job); // (and whatever it started)
    }
    bool running() const override { return WaitForSingleObject (process, 0) == WAIT_TIMEOUT; }

private:
    HANDLE process, job;
};

// one argument as CommandLineToArgvW reads it back
juce::String quoted (const juce::String& a)
{
    if (a.isNotEmpty() && ! a.containsAnyOf (" \t\""))
        return a;
    juce::String out ("\"");
    int slashes = 0;
    for (auto c : a)
    {
        if (c == '\\')
            ++slashes;
        else
        {
            if (c == '"')
                out << juce::String::repeatedString ("\\", slashes + 1);
            slashes = 0;
        }
        out << juce::String::charToString (c);
    }
    return out + juce::String::repeatedString ("\\", slashes) + "\"";
}
} // namespace

std::unique_ptr<HiddenProcess> HiddenProcess::start (const juce::File& program, const juce::StringArray& arguments, const juce::StringArray& env, const juce::File& log)
{
    auto line = quoted (program.getFullPathName());
    for (auto& a : arguments)
        line << " " << quoted (a);
    std::vector<wchar_t> command (line.toWideCharPointer(), line.toWideCharPointer() + wcslen (line.toWideCharPointer()) + 1);
    std::vector<wchar_t> block;
    if (auto* own = GetEnvironmentStringsW())
    {
        for (auto* p = own; *p != 0; p += wcslen (p) + 1)
            block.insert (block.end(), p, p + wcslen (p) + 1);
        FreeEnvironmentStringsW (own);
    }
    for (auto& e : env)
        block.insert (block.end(), e.toWideCharPointer(), e.toWideCharPointer() + wcslen (e.toWideCharPointer()) + 1);
    block.push_back (0);

    SECURITY_ATTRIBUTES sa { sizeof (sa), nullptr, TRUE };
    const HANDLE out = CreateFileW (log.getFullPathName().toWideCharPointer(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    const HANDLE in = CreateFileW (L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    // (only these two are handed on, not every file the app has open)
    HANDLE give[] { out, in };
    SIZE_T size = 0;
    InitializeProcThreadAttributeList (nullptr, 1, 0, &size);
    std::vector<char> list (size);
    STARTUPINFOEXW si {};
    si.StartupInfo.cb = sizeof (si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out;
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST> (list.data());
    PROCESS_INFORMATION pi {};
    bool ok = out != INVALID_HANDLE_VALUE && in != INVALID_HANDLE_VALUE && InitializeProcThreadAttributeList (si.lpAttributeList, 1, 0, &size) != 0;
    if (ok)
    {
        ok = UpdateProcThreadAttribute (si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, give, sizeof (give), nullptr, nullptr) != 0
             && CreateProcessW (program.getFullPathName().toWideCharPointer(), command.data(), nullptr, nullptr, TRUE,
                                CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | BELOW_NORMAL_PRIORITY_CLASS, block.data(),
                                program.getParentDirectory().getFullPathName().toWideCharPointer(), &si.StartupInfo, &pi)
                    != 0;
        DeleteProcThreadAttributeList (si.lpAttributeList);
    }
    for (auto h : give)
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle (h);
    if (! ok)
        return nullptr;
    const HANDLE job = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit {};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limit, sizeof (limit));
    AssignProcessToJobObject (job, pi.hProcess);
    ResumeThread (pi.hThread);
    CloseHandle (pi.hThread);
    return std::make_unique<Process> (pi.hProcess, job);
}
} // namespace bb::platform
