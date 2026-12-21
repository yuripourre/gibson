#pragma once

// Gibson's window as the Windows desktop, what the GNOME extension's pinning
// does on Linux: over the desktop icons and under every app, on the primary
// monitor, with no taskbar button or Alt-Tab entry, never minimized, moved or
// raised. Kept so by subclassing the window GDK made, and placed again when
// Explorer, the displays, the work area or the app in front change.
//
// It stays cloaked (drawn, not shown) until its first frame, so the wallpaper
// shows nothing half-made, and then tells gibson-supervisor to drop its cover.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <gtk/gtk.h>

#include <functional>
#include <memory>

namespace Gibson
{
    class CoverWatch;
    class TrayNotifier;

    class WinDesktop
    {
    public:
        WinDesktop();
        ~WinDesktop();
        WinDesktop(const WinDesktop&) = delete;
        WinDesktop& operator=(const WinDesktop&) = delete;

        // On the window's realize, before it is shown.
        void Attach(GtkWindow* window);
        // A frame was drawn; the first one shows the window.
        void FirstFrame();
        // Pauses Gibson while the desktop cannot be seen.
        void StartCoverWatch(std::function<void(bool paused)> setPaused);

        // The size the window is held at, in GDK's units for `surface`.
        bool LogicalSize(GdkSurface* surface, int& width, int& height) const;

    private:
        static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
        void Place();
        void Uncloak();
        void PresentNewestDialog();

        GtkWindow* m_window{};
        HWND m_hwnd{};
        RECT m_rect{};
        bool m_placing{};
        bool m_cloaked{};
        bool m_firstFrame{};
        gulong m_afterPaint{};
        guint m_fallback{};
        UINT m_taskbarCreated{};
        int m_events{};
        std::unique_ptr<CoverWatch> m_cover;
        std::unique_ptr<TrayNotifier> m_tray;
    };
}
