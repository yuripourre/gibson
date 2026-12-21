#include "DesktopWindow.h"

#include "CoverWatch.h"
#include "TrayNotifier.h"
#include "WinEvents.h"
#include "win/Placement.h"

#include <gdk/win32/gdkwin32.h>

#include <commctrl.h>
#include <dwmapi.h>
#include <wtsapi32.h>

#include <cmath>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr UINT_PTR SubclassId = 1;
        // Shown by then even if no frame came (a GL failure must not leave an
        // invisible window over the desktop icons).
        constexpr guint ShowAnywaySeconds = 3;
        // gibson-supervisor waits for it to drop its cover (src/desktop/win/main.cpp).
        constexpr const wchar_t* ReadyEventName = L"Local\\com.supergamebuilder.Gibson.Desktop.Ready";

        void SetCloak(HWND window, bool cloak)
        {
            const BOOL value = cloak ? TRUE : FALSE;
            DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof(value));
        }

        // Runs `work` in the window's own DPI awareness, so rectangles mean the same to both.
        template <typename F>
        void InWindowDpi(HWND window, F&& work)
        {
            const DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window));
            work();
            if (previous != nullptr)
            {
                SetThreadDpiAwarenessContext(previous);
            }
        }

        const char* AwarenessName(HWND window)
        {
            switch (GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(window)))
            {
            case DPI_AWARENESS_UNAWARE: return "unaware";
            case DPI_AWARENESS_SYSTEM_AWARE: return "system";
            case DPI_AWARENESS_PER_MONITOR_AWARE: return "per monitor";
            default: return "unknown";
            }
        }
    }

    WinDesktop::WinDesktop() = default;

    WinDesktop::~WinDesktop()
    {
        m_cover.reset();
        m_tray.reset();
        if (m_events != 0)
        {
            WinEvents::Get().Unsubscribe(m_events);
        }
        if (m_fallback != 0)
        {
            g_source_remove(m_fallback);
        }
        if (m_hwnd != nullptr && IsWindow(m_hwnd))
        {
            RemoveWindowSubclass(m_hwnd, Proc, SubclassId);
        }
    }

    void WinDesktop::Attach(GtkWindow* window)
    {
        GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(window));
        if (surface == nullptr || !GDK_IS_WIN32_SURFACE(surface))
        {
            return;
        }
        m_window = window;
        m_hwnd = gdk_win32_surface_get_handle(surface);
        m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        SetCloak(m_hwnd, true);
        m_cloaked = true;
        StyleAsDesktop(m_hwnd);
        SetWindowSubclass(m_hwnd, Proc, SubclassId, reinterpret_cast<DWORD_PTR>(this));
        Place();
        std::cout << "desktop window: DPI awareness " << AwarenessName(m_hwnd) << ", " << (m_rect.right - m_rect.left) << "x"
                  << (m_rect.bottom - m_rect.top) << " at " << m_rect.left << "," << m_rect.top << std::endl;

        // Back above the icons whenever the desktop comes to the front (Show
        // Desktop raises it) or a window is minimized or restored.
        m_events = WinEvents::Get().Subscribe([this](DWORD event, HWND) {
            if (event == EVENT_SYSTEM_FOREGROUND || event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND)
            {
                Place();
            }
        });
        m_fallback = g_timeout_add_seconds(ShowAnywaySeconds,
            [](gpointer data) -> gboolean {
                auto* self = static_cast<WinDesktop*>(data);
                self->m_fallback = 0;
                if (self->m_cloaked)
                {
                    std::cerr << "no frame yet; showing the desktop window anyway" << std::endl;
                    self->Uncloak();
                }
                return G_SOURCE_REMOVE;
            },
            this);
        m_tray = std::make_unique<TrayNotifier>([this]() { PresentNewestDialog(); });
    }

    void WinDesktop::FirstFrame()
    {
        if (m_firstFrame || m_hwnd == nullptr)
        {
            return;
        }
        m_firstFrame = true;
        // Shown once the frame is on screen, not when it is only being drawn.
        GdkFrameClock* clock = gdk_surface_get_frame_clock(gtk_native_get_surface(GTK_NATIVE(m_window)));
        if (clock == nullptr)
        {
            Uncloak();
            return;
        }
        m_afterPaint = g_signal_connect(clock, "after-paint", G_CALLBACK(+[](GdkFrameClock* clock, gpointer data) {
            auto* self = static_cast<WinDesktop*>(data);
            g_signal_handler_disconnect(clock, self->m_afterPaint);
            self->m_afterPaint = 0;
            self->Uncloak();
        }), this);
    }

    void WinDesktop::StartCoverWatch(std::function<void(bool paused)> setPaused)
    {
        if (m_hwnd != nullptr && !m_cover)
        {
            m_cover = std::make_unique<CoverWatch>(m_hwnd, std::move(setPaused));
        }
    }

    bool WinDesktop::LogicalSize(GdkSurface* surface, int& width, int& height) const
    {
        if (m_hwnd == nullptr || m_rect.right <= m_rect.left)
        {
            return false;
        }
        const int scale = std::max(1, gdk_surface_get_scale_factor(surface));
        width = static_cast<int>(std::ceil(static_cast<double>(m_rect.right - m_rect.left) / scale));
        height = static_cast<int>(std::ceil(static_cast<double>(m_rect.bottom - m_rect.top) / scale));
        return true;
    }

    void WinDesktop::Place()
    {
        if (m_hwnd == nullptr)
        {
            return;
        }
        InWindowDpi(m_hwnd, [&]() {
            m_rect = DesktopRect();
            m_placing = true;
            KeepJustAbove(m_hwnd, FindIconHost(), m_rect);
            m_placing = false;
        });
    }

    void WinDesktop::Uncloak()
    {
        if (!m_cloaked)
        {
            return;
        }
        m_cloaked = false;
        SetCloak(m_hwnd, false);
        Place();
        if (HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, ReadyEventName))
        {
            SetEvent(ready);
            CloseHandle(ready);
        }
    }

    // A balloon was clicked: what it is about waits in Gibson's own window.
    void WinDesktop::PresentNewestDialog()
    {
        GListModel* toplevels = gtk_window_get_toplevels();
        for (guint i = g_list_model_get_n_items(toplevels); i > 0; --i)
        {
            g_autoptr(GtkWindow) window = GTK_WINDOW(g_list_model_get_item(toplevels, i - 1));
            if (window != m_window && gtk_widget_get_visible(GTK_WIDGET(window)))
            {
                gtk_window_present(window);
                return;
            }
        }
    }

    LRESULT CALLBACK WinDesktop::Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<WinDesktop*>(data);
        switch (message)
        {
        case WM_WINDOWPOSCHANGING:
        {
            const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
            auto* position = reinterpret_cast<WINDOWPOS*>(lParam);
            // Nobody else moves it in the z-order: clicking it activates it
            // without raising it over the apps.
            if (!self->m_placing)
            {
                position->flags |= SWP_NOZORDER;
            }
            if (self->m_rect.right > self->m_rect.left)
            {
                position->x = self->m_rect.left;
                position->y = self->m_rect.top;
                position->cx = self->m_rect.right - self->m_rect.left;
                position->cy = self->m_rect.bottom - self->m_rect.top;
                position->flags &= ~static_cast<UINT>(SWP_NOMOVE | SWP_NOSIZE);
            }
            return result;
        }
        case WM_STYLECHANGING:
        {
            auto* style = reinterpret_cast<STYLESTRUCT*>(lParam);
            const auto keep = [&]() {
                if (wParam == static_cast<WPARAM>(GWL_STYLE))
                {
                    style->styleNew = static_cast<DWORD>(DesktopStyle(style->styleNew));
                }
                else if (wParam == static_cast<WPARAM>(GWL_EXSTYLE))
                {
                    style->styleNew = static_cast<DWORD>(DesktopExStyle(style->styleNew));
                }
            };
            keep();
            const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
            keep();
            return result;
        }
        case WM_SYSCOMMAND:
            switch (wParam & 0xFFF0)
            {
            case SC_MINIMIZE:
            case SC_MAXIMIZE:
            case SC_RESTORE:
            case SC_MOVE:
            case SC_SIZE:
            case SC_CLOSE:
                return 0;
            default:
                break;
            }
            break;
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED)
            {
                ShowWindowAsync(window, SW_SHOWNOACTIVATE);
            }
            break;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
        {
            const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
            self->Place();
            return result;
        }
        case WM_SETTINGCHANGE:
            if (wParam == SPI_SETWORKAREA)
            {
                self->Place();
            }
            break;
        case WM_WTSSESSION_CHANGE:
            if (self->m_cover)
            {
                self->m_cover->OnSessionChange(wParam);
            }
            return 0;
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, Proc, SubclassId);
            self->m_hwnd = nullptr;
            break;
        default:
            // Explorer started again: the icon host is a new window.
            if (message == self->m_taskbarCreated && message != 0)
            {
                self->Place();
            }
            break;
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }
}
