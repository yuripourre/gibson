// gibson-supervisor: Gibson as the Windows desktop, doing what the GNOME
// extension does on Linux. Started at login from the Run key, it starts
// gibson-desktop.exe (no console, its output in %LOCALAPPDATA%\gibson\gibson.log),
// starts it again when it exits (1, 2, 4 ... 30 seconds apart, from 1 again
// after a run of a minute), and covers the wallpaper with the theme's color
// until Gibson's first frame.
//
//   gibson-supervisor                     the supervisor (one per session)
//   gibson-supervisor --install           start at login, and start now
//   gibson-supervisor --uninstall         stop, and no longer start at login
//   gibson-supervisor --start | --stop | --restart
//   gibson-supervisor --detach PROG ARGS  start PROG on its own and return at once
//   gibson-supervisor --notify TITLE BODY a notification, for scripts
//
// It links no GLib (at login the MSYS2 DLLs are not on PATH yet); the folders
// to put on PATH come from gibson-supervisor.ini beside it (make install).

#include "Backoff.h"
#include "LauncherConfig.h"
#include "WinQuote.h"
#include "win/Placement.h"

#include <shellapi.h>
#include <shlobj.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace
{
    using Gibson::RestartBackoff;

    constexpr const wchar_t* SupervisorMutex = L"Local\\com.supergamebuilder.Gibson.Supervisor";
    constexpr const wchar_t* StopEventName = L"Local\\com.supergamebuilder.Gibson.Supervisor.Stop";
    constexpr const wchar_t* RestartEventName = L"Local\\com.supergamebuilder.Gibson.Supervisor.Restart";
    // Gibson opens these too (src/ui/main.cpp, src/ui/win/DesktopWindow.cpp).
    constexpr const wchar_t* QuitEventName = L"Local\\com.supergamebuilder.Gibson.Desktop.Quit";
    constexpr const wchar_t* ReadyEventName = L"Local\\com.supergamebuilder.Gibson.Desktop.Ready";
    constexpr const wchar_t* RunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr const wchar_t* RunValue = L"Gibson";
    constexpr const wchar_t* CoverClass = L"GibsonDesktopCover";
    constexpr const wchar_t* NotifyClass = L"GibsonDesktopNotify";

    constexpr LONGLONG MaxLogBytes = 4LL * 1024 * 1024;
    constexpr DWORD QuitGraceMs = 5000;
    constexpr DWORD StopWaitMs = 15000;
    constexpr DWORD NotifyShowMs = 9000;
    constexpr UINT NotifyCallback = WM_APP + 1;
    constexpr UINT NotifyId = 1;
    // src/model/Theme.h: the dark and light themes' background.
    constexpr COLORREF DarkBackground = RGB(0x08, 0x1a, 0x4a);
    constexpr COLORREF LightBackground = RGB(0xcd, 0xdc, 0xf2);

    // ----- Text -----

    std::wstring Widen(const std::string& text)
    {
        const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(length > 0 ? length : 0), L'\0');
        if (length > 0)
        {
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
        }
        return out;
    }

    std::string Narrow(const std::wstring& text)
    {
        const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(length > 0 ? length : 0), '\0');
        if (length > 0)
        {
            WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
        }
        return out;
    }

    // To the caller's terminal when there is one (a GUI program has none of its own).
    void Say(const std::wstring& text)
    {
        const HANDLE error = GetStdHandle(STD_ERROR_HANDLE);
        if (error == nullptr || error == INVALID_HANDLE_VALUE)
        {
            return;
        }
        const std::string line = Narrow(text) + "\n";
        DWORD written = 0;
        WriteFile(error, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    }

    // ----- Places -----

    std::wstring SelfPath()
    {
        std::wstring path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (length < path.size())
            {
                path.resize(length);
                return path;
            }
            path.resize(path.size() * 2);
        }
    }

    std::wstring FolderOf(const std::wstring& path)
    {
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring{L"."} : path.substr(0, slash);
    }

    std::wstring KnownFolder(REFKNOWNFOLDERID id)
    {
        PWSTR found = nullptr;
        std::wstring path;
        if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &found)))
        {
            path = found;
        }
        CoTaskMemFree(found);
        return path;
    }

    std::wstring LogFolder()
    {
        const std::wstring folder = KnownFolder(FOLDERID_LocalAppData) + L"\\gibson";
        CreateDirectoryW(folder.c_str(), nullptr);
        return folder;
    }

    std::string ReadText(const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        std::string text;
        char buffer[4096];
        DWORD read = 0;
        while (ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read > 0)
        {
            text.append(buffer, read);
        }
        CloseHandle(file);
        return text;
    }

    std::wstring Environment(const wchar_t* name)
    {
        const DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
        if (length == 0)
        {
            return {};
        }
        std::wstring value(length, L'\0');
        value.resize(GetEnvironmentVariableW(name, value.data(), length));
        return value;
    }

    // What a login start lacks next to an MSYS2 shell, the same however this
    // was started: the MSYS2 folders first on PATH (Gibson's DLLs, and MSYS's
    // bash before WSL's), MSYSTEM, and no HOME (MSYS's bash finds its own;
    // GLib would otherwise see a different home than at login).
    void PrepareEnvironment(const std::wstring& folder)
    {
        const Gibson::LauncherConfig config = Gibson::ParseLauncherConfig(ReadText(folder + L"\\gibson-supervisor.ini"));
        std::vector<std::string> first = config.path;
        first.push_back(Narrow(folder));
        SetEnvironmentVariableW(L"PATH", Widen(Gibson::PrependPath(first, Narrow(Environment(L"PATH")))).c_str());
        if (!config.msystem.empty() && Environment(L"MSYSTEM").empty())
        {
            SetEnvironmentVariableW(L"MSYSTEM", Widen(config.msystem).c_str());
        }
        SetEnvironmentVariableW(L"HOME", nullptr);
    }

    // ----- The log -----

    std::string Now()
    {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        char text[32];
        std::snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u:%02u", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
        return text;
    }

    class Log
    {
    public:
        explicit Log(std::wstring path)
            : m_path{std::move(path)}
        {
        }
        ~Log() { Close(); }

        // An inheritable handle for the child's output, rotated when too long.
        HANDLE Open()
        {
            Close();
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (GetFileAttributesExW(m_path.c_str(), GetFileExInfoStandard, &data) &&
                ((static_cast<LONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow) > MaxLogBytes)
            {
                MoveFileExW(m_path.c_str(), (m_path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
            }
            SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
            m_file = CreateFileW(m_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit, OPEN_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            return m_file;
        }

        void Write(const std::string& line)
        {
            if (m_file == INVALID_HANDLE_VALUE && Open() == INVALID_HANDLE_VALUE)
            {
                return;
            }
            const std::string text = "== " + Now() + " " + line + "\r\n";
            DWORD written = 0;
            WriteFile(m_file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        }

        void Close()
        {
            if (m_file != INVALID_HANDLE_VALUE)
            {
                CloseHandle(m_file);
                m_file = INVALID_HANDLE_VALUE;
            }
        }

    private:
        std::wstring m_path;
        HANDLE m_file{INVALID_HANDLE_VALUE};
    };

    // ----- The cover -----

    bool AppsDark()
    {
        DWORD light = 0;
        DWORD size = sizeof(light);
        const LSTATUS read = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
            RRF_RT_REG_DWORD, nullptr, &light, &size);
        return read != ERROR_SUCCESS || light == 0;
    }

    bool g_ending = false;

    LRESULT CALLBACK CoverProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_QUERYENDSESSION:
            // Logging off: Gibson goes too, and must not be started again.
            g_ending = true;
            return TRUE;
        case WM_ENDSESSION:
            g_ending = wParam != FALSE;
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    // A plain window of the theme's color where Gibson will be, so the
    // wallpaper never flashes while Gibson starts or restarts.
    class Cover
    {
    public:
        Cover()
        {
            WNDCLASSEXW type{};
            type.cbSize = sizeof(type);
            type.lpfnWndProc = CoverProc;
            type.hInstance = GetModuleHandleW(nullptr);
            type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            type.lpszClassName = CoverClass;
            RegisterClassExW(&type);
            m_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CoverClass, L"Gibson", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                type.hInstance, nullptr);
        }
        ~Cover()
        {
            if (m_window != nullptr)
            {
                DestroyWindow(m_window);
            }
            if (m_brush != nullptr)
            {
                DeleteObject(m_brush);
            }
        }

        void Show()
        {
            if (m_window == nullptr)
            {
                return;
            }
            const HBRUSH brush = CreateSolidBrush(AppsDark() ? DarkBackground : LightBackground);
            SetClassLongPtrW(m_window, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(brush));
            if (m_brush != nullptr)
            {
                DeleteObject(m_brush);
            }
            m_brush = brush;
            Gibson::KeepJustAbove(m_window, Gibson::FindIconHost(), Gibson::DesktopRect());
            ShowWindow(m_window, SW_SHOWNOACTIVATE);
            InvalidateRect(m_window, nullptr, TRUE);
        }

        void Hide()
        {
            if (m_window != nullptr)
            {
                ShowWindow(m_window, SW_HIDE);
            }
        }

    private:
        HWND m_window{};
        HBRUSH m_brush{};
    };

    // ----- Waiting -----

    // Waits for one of `handles` (its index), `timeout` ms passing (-1), while
    // answering the cover's messages.
    int Wait(const std::vector<HANDLE>& handles, DWORD timeout)
    {
        const ULONGLONG until = timeout == INFINITE ? 0 : GetTickCount64() + timeout;
        for (;;)
        {
            DWORD left = INFINITE;
            if (timeout != INFINITE)
            {
                const ULONGLONG now = GetTickCount64();
                if (now >= until)
                {
                    return -1;
                }
                left = static_cast<DWORD>(until - now);
            }
            const DWORD woke = MsgWaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, left, QS_ALLINPUT);
            if (woke == WAIT_TIMEOUT)
            {
                return -1;
            }
            if (woke < WAIT_OBJECT_0 + handles.size())
            {
                return static_cast<int>(woke - WAIT_OBJECT_0);
            }
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }

    // ----- Starting processes -----

    HANDLE NullInput()
    {
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        return CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    }

    // Starts `argv` without waiting, in `cwd` (empty: this one's); first
    // leaving any job, so that it lives on when whatever started this ends.
    bool StartDetached(const std::vector<std::wstring>& argv, DWORD flags, const std::wstring& cwd = {})
    {
        std::wstring line = Gibson::JoinWinArgs(argv);
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        for (const DWORD breakaway : {static_cast<DWORD>(CREATE_BREAKAWAY_FROM_JOB), 0UL})
        {
            if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags | breakaway | CREATE_UNICODE_ENVIRONMENT, nullptr,
                    cwd.empty() ? nullptr : cwd.c_str(), &startup, &process))
            {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
                return true;
            }
        }
        return false;
    }

    struct Child
    {
        HANDLE process{};
        ULONGLONG started{};
    };

    // Gibson, with no console window (its children share the hidden one),
    // in `job` so that it ends with this supervisor.
    Child Launch(const std::wstring& exe, HANDLE job, Log& log)
    {
        const HANDLE output = log.Open();
        log.Write("starting " + Narrow(exe));
        const HANDLE input = NullInput();
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK;
        startup.hStdInput = input;
        startup.hStdOutput = output;
        startup.hStdError = output;
        std::wstring line = Gibson::QuoteWinArg(exe);
        const std::wstring cwd = KnownFolder(FOLDERID_Profile);
        PROCESS_INFORMATION process{};
        Child child;
        if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, nullptr,
                cwd.empty() ? nullptr : cwd.c_str(), &startup, &process))
        {
            AssignProcessToJobObject(job, process.hProcess);
            ResumeThread(process.hThread);
            CloseHandle(process.hThread);
            child.process = process.hProcess;
            child.started = GetTickCount64();
        }
        else
        {
            log.Write("cannot start it (error " + std::to_string(GetLastError()) + ")");
        }
        if (input != INVALID_HANDLE_VALUE)
        {
            CloseHandle(input);
        }
        log.Close();
        return child;
    }

    // Asks Gibson to quit, then ends it. Only Gibson: what it opened, and an
    // update it started, live on.
    void StopChild(Child& child, HANDLE quit)
    {
        if (child.process == nullptr)
        {
            return;
        }
        SetEvent(quit);
        if (WaitForSingleObject(child.process, QuitGraceMs) != WAIT_OBJECT_0)
        {
            TerminateProcess(child.process, 1);
            WaitForSingleObject(child.process, QuitGraceMs);
        }
        CloseHandle(child.process);
        child.process = nullptr;
    }

    // ----- The supervisor -----

    int Supervise()
    {
        // Owned for as long as it runs: --stop waits to own it.
        const HANDLE mutex = CreateMutexW(nullptr, TRUE, SupervisorMutex);
        if (mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
        {
            return 0;
        }
        if (auto* setAwareness = reinterpret_cast<BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT)>(
                reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))))
        {
            setAwareness(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
        const std::wstring folder = FolderOf(SelfPath());
        const std::wstring exe = folder + L"\\gibson-desktop.exe";
        PrepareEnvironment(folder);
        const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, StopEventName);
        const HANDLE restart = CreateEventW(nullptr, FALSE, FALSE, RestartEventName);
        const HANDLE quit = CreateEventW(nullptr, FALSE, FALSE, QuitEventName);
        const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, ReadyEventName);
        // Gibson is the job's only process: it ends with this supervisor,
        // while everything Gibson starts breaks away on its own.
        const HANDLE job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

        Log log{LogFolder() + L"\\gibson.log"};
        Cover cover;
        RestartBackoff backoff;
        Child child;
        for (;;)
        {
            if (g_ending)
            {
                break;
            }
            ResetEvent(ready);
            // A quit nobody took (Gibson had crashed) would end the next one at once.
            ResetEvent(quit);
            cover.Show();
            child = Launch(exe, job, log);

            int woke = -1;
            bool shown = false;
            while (child.process != nullptr)
            {
                std::vector<HANDLE> handles{child.process, stop, restart};
                if (!shown)
                {
                    handles.push_back(ready);
                }
                woke = Wait(handles, INFINITE);
                if (woke == 3)
                {
                    shown = true;
                    cover.Hide();
                    continue;
                }
                break;
            }
            if (woke == 1 || g_ending)
            {
                StopChild(child, quit);
                break;
            }
            if (woke == 2)
            {
                log.Write("restarting on request");
                StopChild(child, quit);
                backoff.Reset();
                continue;
            }

            // It exited, or could not start.
            double ran = 0;
            if (child.process != nullptr)
            {
                DWORD code = 0;
                GetExitCodeProcess(child.process, &code);
                ran = static_cast<double>(GetTickCount64() - child.started) / 1000.0;
                CloseHandle(child.process);
                child.process = nullptr;
                log.Write("exited with " + std::to_string(code) + " after " + std::to_string(static_cast<long>(ran)) + " s");
            }
            if (g_ending)
            {
                break;
            }
            const int delay = backoff.OnExit(ran);
            log.Write("starting again in " + std::to_string(delay) + " s");
            if (!backoff.CoverAllowed())
            {
                cover.Hide();
            }
            const int waited = Wait({stop, restart}, static_cast<DWORD>(delay) * 1000);
            if (waited == 0)
            {
                break;
            }
            if (waited == 1)
            {
                backoff.Reset();
            }
        }
        cover.Hide();
        log.Write("stopped");
        CloseHandle(job);
        // Gone before the mutex says so: a --restart after --stop finds nothing to signal.
        for (const HANDLE event : {stop, restart, quit, ready})
        {
            CloseHandle(event);
        }
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 0;
    }

    // ----- Commands -----

    bool SupervisorRunning()
    {
        const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, SupervisorMutex);
        if (mutex == nullptr)
        {
            return false;
        }
        CloseHandle(mutex);
        return true;
    }

    int Start()
    {
        if (SupervisorRunning())
        {
            Say(L"Gibson is already the desktop.");
            return 0;
        }
        if (!StartDetached({SelfPath()}, 0, KnownFolder(FOLDERID_Profile)))
        {
            Say(L"cannot start gibson-supervisor");
            return 1;
        }
        return 0;
    }

    bool Signal(const wchar_t* name)
    {
        const HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (event == nullptr)
        {
            return false;
        }
        SetEvent(event);
        CloseHandle(event);
        return true;
    }

    int Stop()
    {
        const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, SupervisorMutex);
        if (mutex == nullptr || !Signal(StopEventName))
        {
            if (mutex != nullptr)
            {
                CloseHandle(mutex);
            }
            return 0;
        }
        // Owning it means the supervisor has gone.
        const DWORD waited = WaitForSingleObject(mutex, StopWaitMs);
        if (waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED)
        {
            ReleaseMutex(mutex);
        }
        CloseHandle(mutex);
        return waited == WAIT_TIMEOUT ? 1 : 0;
    }

    int Restart()
    {
        if (!Signal(RestartEventName))
        {
            Say(L"Gibson is not running as the desktop; nothing to restart.");
            return 1;
        }
        return 0;
    }

    int Install()
    {
        const std::wstring command = Gibson::QuoteWinArg(SelfPath());
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, RunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS ||
            RegSetValueExW(key, RunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
        {
            if (key != nullptr)
            {
                RegCloseKey(key);
            }
            Say(L"cannot add Gibson to the programs that start at login");
            return 1;
        }
        RegCloseKey(key);
        return Start();
    }

    int Uninstall()
    {
        const int stopped = Stop();
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RunKey, RunValue);
        return stopped;
    }

    int Detach(const std::vector<std::wstring>& argv)
    {
        if (argv.empty())
        {
            Say(L"usage: gibson-supervisor --detach PROGRAM [ARGS...]");
            return 2;
        }
        // Its own hidden console and process group: no window, and nothing
        // (a supervisor ending the tree it started) reaches it through us.
        return StartDetached(argv, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP) ? 0 : 1;
    }

    LRESULT CALLBACK NotifyProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == NotifyCallback)
        {
            const UINT event = LOWORD(lParam);
            if (event == NIN_BALLOONTIMEOUT || event == NIN_BALLOONUSERCLICK || event == NIN_BALLOONHIDE)
            {
                PostQuitMessage(0);
            }
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    void CopyText(wchar_t* to, size_t room, const std::wstring& text)
    {
        wcsncpy(to, text.c_str(), room - 1);
        to[room - 1] = L'\0';
    }

    int Notify(const std::wstring& title, const std::wstring& body)
    {
        WNDCLASSEXW type{};
        type.cbSize = sizeof(type);
        type.lpfnWndProc = NotifyProc;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = NotifyClass;
        RegisterClassExW(&type);
        const HWND window = CreateWindowExW(0, NotifyClass, L"Gibson", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, type.hInstance, nullptr);
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = window;
        icon.uID = NotifyId;
        icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_INFO;
        icon.uCallbackMessage = NotifyCallback;
        icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        CopyText(icon.szTip, std::size(icon.szTip), L"Gibson");
        CopyText(icon.szInfoTitle, std::size(icon.szInfoTitle), title);
        CopyText(icon.szInfo, std::size(icon.szInfo), body.empty() ? title : body);
        icon.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        if (window == nullptr || !Shell_NotifyIconW(NIM_ADD, &icon))
        {
            return 1;
        }
        SetTimer(window, 1, NotifyShowMs, nullptr);
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            if (message.message == WM_TIMER)
            {
                break;
            }
            DispatchMessageW(&message);
        }
        Shell_NotifyIconW(NIM_DELETE, &icon);
        DestroyWindow(window);
        return 0;
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> argv(args, args + count);
    LocalFree(args);
    const std::wstring command = argv.size() > 1 ? argv[1] : std::wstring{};
    if (command.empty())
    {
        return Supervise();
    }
    if (command == L"--install")
    {
        return Install();
    }
    if (command == L"--uninstall")
    {
        return Uninstall();
    }
    if (command == L"--start")
    {
        return Start();
    }
    if (command == L"--stop")
    {
        return Stop();
    }
    if (command == L"--restart")
    {
        return Restart();
    }
    if (command == L"--detach")
    {
        return Detach(std::vector<std::wstring>(argv.begin() + 2, argv.end()));
    }
    if (command == L"--notify")
    {
        return Notify(argv.size() > 2 ? argv[2] : L"Gibson", argv.size() > 3 ? argv[3] : L"");
    }
    Say(L"usage: gibson-supervisor [--install | --uninstall | --start | --stop | --restart | --detach PROGRAM ARGS... | --notify TITLE BODY]");
    return 2;
}
