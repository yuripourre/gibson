#pragma once

// What happens to other apps' windows (opened, closed, shown, hidden,
// minimized, focused, retitled, moved to another virtual desktop), as GNOME
// Shell tells the extension. One set of WinEvent hooks for the process,
// installed on the main thread while anyone listens; their callbacks run there
// too, from GTK's message pump.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <functional>
#include <map>
#include <vector>

namespace Gibson
{
    class WinEvents
    {
    public:
        // `window` is a top-level window, or null for EVENT_SYSTEM_DESKTOPSWITCH.
        using Handler = std::function<void(DWORD event, HWND window)>;

        static WinEvents& Get();

        int Subscribe(Handler handler);
        void Unsubscribe(int id);

        // While asked for, also EVENT_OBJECT_LOCATIONCHANGE for the windows
        // of the app in front: the one that maximizes, restores and moves.
        // Not for every app, which would wake Gibson on every mouse move.
        void FollowForeground(bool follow);

    private:
        WinEvents() = default;
        static void CALLBACK OnEvent(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD time);
        void Install();
        void Remove();
        void FollowApp(HWND foreground);
        void Dispatch(DWORD event, HWND window);

        std::map<int, Handler> m_handlers;
        int m_next{1};
        std::vector<HWINEVENTHOOK> m_hooks;
        int m_following{};
        HWINEVENTHOOK m_location{};
        DWORD m_locationPid{};
    };
}
