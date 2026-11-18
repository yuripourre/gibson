#pragma once

// Notifications on the Windows desktop: a balloon from a notification-area
// icon, which Windows shows as a toast. The icon is there only while a balloon
// is. Notifications with buttons still open Gibson's own window for the answer
// (ShareNotifier falls back to it), so this only says something happened.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <functional>
#include <string>

namespace Gibson
{
    class TrayNotifier
    {
    public:
        // `clicked` runs on the main thread when the balloon is clicked.
        explicit TrayNotifier(std::function<void()> clicked);
        ~TrayNotifier();
        TrayNotifier(const TrayNotifier&) = delete;
        TrayNotifier& operator=(const TrayNotifier&) = delete;

        // The one the desktop window made, or null (a windowed Gibson has none).
        static TrayNotifier* Current();

        // Replaces a balloon still showing. Returns whether Windows took it.
        bool Show(const std::string& title, const std::string& body);

    private:
        static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
        void Remove();

        HWND m_window{};
        bool m_added{};
        UINT m_taskbarCreated{};
        std::function<void()> m_clicked;
    };
}
