#include "TopWindows.h"

#include "WinPort.h"

#include <dwmapi.h>

namespace Gibson
{
    namespace
    {
#ifndef DWM_CLOAKED_SHELL
        constexpr DWORD DWM_CLOAKED_SHELL = 0x2;
#endif
        constexpr int TitleChars = 512;
        constexpr int ClassChars = 256;

        std::string ClassName(HWND window)
        {
            wchar_t name[ClassChars];
            const int length = GetClassNameW(window, name, ClassChars);
            return length > 0 ? Narrow(std::wstring(name, static_cast<size_t>(length))) : std::string{};
        }

        // Alt-Tab shows one window per owner group: the walk from the root
        // owner through its last active popups, stopping at a visible one.
        bool AltTabRoot(HWND window)
        {
            HWND walk = GetAncestor(window, GA_ROOTOWNER);
            HWND tried = nullptr;
            while ((tried = GetLastActivePopup(walk)) != walk)
            {
                if (IsWindowVisible(tried))
                {
                    break;
                }
                walk = tried;
            }
            return walk == window;
        }

        // A store app's frame (ApplicationFrameWindow) belongs to the frame
        // host; the app is the CoreWindow inside it from another process.
        DWORD AppProcessOf(HWND window, const std::string& className, DWORD framePid)
        {
            if (className != "ApplicationFrameWindow")
            {
                return framePid;
            }
            struct Search
            {
                DWORD framePid;
                DWORD found;
            } search{framePid, 0};
            EnumChildWindows(
                window,
                [](HWND child, LPARAM param) -> BOOL {
                    auto* search = reinterpret_cast<Search*>(param);
                    DWORD pid = 0;
                    GetWindowThreadProcessId(child, &pid);
                    if (pid != search->framePid && ClassName(child) == "Windows.UI.Core.CoreWindow")
                    {
                        search->found = pid;
                        return FALSE;
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&search));
            return search.found;
        }

        Box ToBox(const RECT& rect)
        {
            return {rect.left, rect.top, rect.right, rect.bottom};
        }
    }

    PhysicalPixels::PhysicalPixels()
        : m_previous{SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)}
    {
    }

    PhysicalPixels::~PhysicalPixels()
    {
        if (m_previous != nullptr)
        {
            SetThreadDpiAwarenessContext(m_previous);
        }
    }

    Box PrimaryMonitorBox()
    {
        PhysicalPixels physical;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
        return ToBox(info.rcMonitor);
    }

    std::string ProcessImagePath(DWORD pid)
    {
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process == nullptr)
        {
            return {};
        }
        wchar_t path[MAX_PATH];
        DWORD length = MAX_PATH;
        std::string found;
        if (QueryFullProcessImageNameW(process, 0, path, &length))
        {
            found = Narrow(std::wstring(path, length));
        }
        CloseHandle(process);
        return found;
    }

    std::vector<TopWindow> ReadTopWindows()
    {
        PhysicalPixels physical;
        std::vector<HWND> handles;
        EnumWindows(
            [](HWND window, LPARAM param) -> BOOL {
                reinterpret_cast<std::vector<HWND>*>(param)->push_back(window);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&handles));

        const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        const DWORD self = GetCurrentProcessId();
        std::vector<TopWindow> windows;
        windows.reserve(handles.size());
        for (const HWND handle : handles)
        {
            TopWindow window;
            window.hwnd = handle;
            WindowFacts& facts = window.facts;
            facts.visible = IsWindowVisible(handle) != FALSE;
            DWORD threadPid = 0;
            GetWindowThreadProcessId(handle, &threadPid);
            facts.ownProcess = threadPid == self;
            // Invisible windows are most of them, and nothing below needs them.
            if (!facts.visible)
            {
                windows.push_back(std::move(window));
                continue;
            }
            const LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
            const LONG_PTR exStyle = GetWindowLongPtrW(handle, GWL_EXSTYLE);
            facts.minimized = IsIconic(handle) != FALSE;
            facts.maximized = IsZoomed(handle) != FALSE;
            facts.toolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
            facts.appWindow = (exStyle & WS_EX_APPWINDOW) != 0;
            facts.noActivate = (exStyle & WS_EX_NOACTIVATE) != 0;
            facts.transparent = (exStyle & WS_EX_TRANSPARENT) != 0;
            facts.canMinimize = (style & WS_MINIMIZEBOX) != 0;
            facts.altTabRoot = AltTabRoot(handle);
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(handle, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
            {
                facts.cloaked = cloaked != 0;
                facts.cloakedByShell = (cloaked & DWM_CLOAKED_SHELL) != 0;
            }
            facts.className = ClassName(handle);
            // Asking for our own window's title would send it a message, and
            // this may run off the main thread; Gibson leaves itself out anyway.
            if (!facts.ownProcess)
            {
                wchar_t title[TitleChars];
                const int length = GetWindowTextW(handle, title, TitleChars);
                window.title = length > 0 ? Narrow(std::wstring(title, static_cast<size_t>(length))) : std::string{};
            }
            facts.emptyTitle = window.title.empty();
            RECT frame{};
            if (FAILED(DwmGetWindowAttribute(handle, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
            {
                GetWindowRect(handle, &frame);
            }
            facts.frame = ToBox(frame);
            facts.onPrimary = MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST) == primary;
            window.pid = AppProcessOf(handle, facts.className, threadPid);
            windows.push_back(std::move(window));
        }
        return windows;
    }
}
