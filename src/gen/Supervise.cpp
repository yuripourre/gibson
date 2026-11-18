// gibson-gen supervise <seconds> <shell> <script>
// The Windows stand-in for the /bin/sh supervisor: it writes pid and status in
// the job folder, runs the worker, and stops the tree when the time is up.

#include "WinPort.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    constexpr int ExitFail = 127;
    constexpr int KillWaitMs = 5000;
    constexpr DWORD StillRunning = 259;

    bool WriteText(const wchar_t* path, const std::string& text)
    {
        const HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        DWORD written = 0;
        const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        CloseHandle(file);
        return ok && written == text.size();
    }

}

int SuperviseMain(int argc, char** argv)
{
    if (argc < 5)
    {
        return ExitFail;
    }
    const int seconds = std::max(1, std::atoi(argv[2]));
    const std::string shell = argv[3];
    const std::string script = argv[4];
    WriteText(L"pid", std::to_string(GetCurrentProcessId()) + "\n");

    std::vector<std::string> args;
    if (shell.find("powershell") != std::string::npos || shell.find("pwsh") != std::string::npos)
    {
        args = {shell, "-NoProfile", "-Command", script};
    }
    else
    {
        args = {shell, "-lc", script};
    }
    std::wstring command = CommandLine(args);
    SECURITY_ATTRIBUTES inherit{};
    inherit.nLength = sizeof(inherit);
    inherit.bInheritHandle = TRUE;
    const HANDLE log = CreateFileW(L"log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    const HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nul;
    startup.hStdOutput = log == INVALID_HANDLE_VALUE ? nul : log;
    startup.hStdError = startup.hStdOutput;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW, nullptr, nullptr,
        &startup, &process);
    if (nul != INVALID_HANDLE_VALUE)
    {
        CloseHandle(nul);
    }
    if (log != INVALID_HANDLE_VALUE)
    {
        CloseHandle(log);
    }
    if (!started)
    {
        WriteText(L"status", std::to_string(ExitFail) + "\n");
        return ExitFail;
    }
    const DWORD wait = WaitForSingleObject(process.hProcess, static_cast<DWORD>(seconds) * 1000);
    if (wait == WAIT_TIMEOUT)
    {
        WriteText(L"timed-out", "1\n");
        KillProcessTree(process.dwProcessId);
        WaitForSingleObject(process.hProcess, KillWaitMs);
    }
    DWORD code = ExitFail;
    GetExitCodeProcess(process.hProcess, &code);
    if (code == StillRunning)
    {
        code = ExitFail;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    WriteText(L"status", std::to_string(code) + "\n");
    return static_cast<int>(code);
}
