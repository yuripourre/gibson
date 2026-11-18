#pragma once

// Pausing on Windows, as the GNOME extension decides it: while a window on the
// primary monitor is maximized or fullscreen in front of Gibson, while the
// session is locked or disconnected, and while another desktop (UAC's, the
// lock screen's) has the input. Decided 100 ms after things settle.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <glib.h>

#include <functional>
#include <optional>

namespace Gibson
{
    class CoverWatch
    {
    public:
        // `self` is Gibson's window; it gets WM_WTSSESSION_CHANGE, which its
        // owner passes to OnSessionChange.
        CoverWatch(HWND self, std::function<void(bool paused)> setPaused);
        ~CoverWatch();
        CoverWatch(const CoverWatch&) = delete;
        CoverWatch& operator=(const CoverWatch&) = delete;

        void OnSessionChange(WPARAM change);

    private:
        void Schedule();
        void Evaluate();

        HWND m_self{};
        std::function<void(bool)> m_setPaused;
        int m_events{};
        bool m_registered{};
        guint m_pending{};
        bool m_locked{};
        bool m_disconnected{};
        std::optional<bool> m_paused;
    };
}
