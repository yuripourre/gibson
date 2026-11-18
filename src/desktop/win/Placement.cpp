#include "Placement.h"

#include <shellapi.h>

namespace Gibson
{
    HWND FindIconHost()
    {
        HWND host = nullptr;
        EnumWindows(
            [](HWND top, LPARAM param) -> BOOL {
                if (FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr) != nullptr)
                {
                    *reinterpret_cast<HWND*>(param) = top;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&host));
        return host != nullptr ? host : FindWindowW(L"Progman", nullptr);
    }

    namespace
    {
        MONITORINFO PrimaryMonitor()
        {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
            return info;
        }

        bool Same(const RECT& a, const RECT& b)
        {
            return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
        }
    }

    RECT PrimaryMonitorRect()
    {
        return PrimaryMonitor().rcMonitor;
    }

    RECT DesktopRect()
    {
        const MONITORINFO monitor = PrimaryMonitor();
        RECT rect = monitor.rcWork;
        if (!Same(rect, monitor.rcMonitor))
        {
            return rect;
        }
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        if ((SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE) == 0 || !SHAppBarMessage(ABM_GETTASKBARPOS, &bar))
        {
            return rect;
        }
        RECT overlap{};
        if (!IntersectRect(&overlap, &bar.rc, &monitor.rcMonitor))
        {
            return rect;
        }
        switch (bar.uEdge)
        {
        case ABE_LEFT: ++rect.left; break;
        case ABE_TOP: ++rect.top; break;
        case ABE_RIGHT: --rect.right; break;
        default: --rect.bottom; break;
        }
        return rect;
    }

    LONG_PTR DesktopStyle(LONG_PTR style)
    {
        style &= ~static_cast<LONG_PTR>(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU);
        return style | WS_POPUP;
    }

    LONG_PTR DesktopExStyle(LONG_PTR exStyle)
    {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
        return exStyle | WS_EX_TOOLWINDOW;
    }

    void StyleAsDesktop(HWND window)
    {
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
        const LONG_PTR exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (DesktopStyle(style) != style)
        {
            SetWindowLongPtrW(window, GWL_STYLE, DesktopStyle(style));
        }
        if (DesktopExStyle(exStyle) != exStyle)
        {
            SetWindowLongPtrW(window, GWL_EXSTYLE, DesktopExStyle(exStyle));
        }
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    void KeepJustAbove(HWND self, HWND host, const RECT& rect)
    {
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        constexpr UINT Flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        if (host == nullptr || !IsWindow(host))
        {
            SetWindowPos(self, HWND_BOTTOM, rect.left, rect.top, width, height, Flags);
            return;
        }
        // The same band as the host: above it means nothing when one of the two is topmost.
        const bool hostTopmost = (GetWindowLongPtrW(host, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        const bool selfTopmost = (GetWindowLongPtrW(self, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        if (hostTopmost != selfTopmost)
        {
            SetWindowPos(self, hostTopmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | Flags);
        }
        HWND above = GetWindow(host, GW_HWNDPREV);
        if (above == self)
        {
            SetWindowPos(self, nullptr, rect.left, rect.top, width, height, Flags | SWP_NOZORDER);
            return;
        }
        // Placed after the window above the host is placed between the two.
        SetWindowPos(self, above != nullptr ? above : HWND_TOP, rect.left, rect.top, width, height, Flags);
    }
}
