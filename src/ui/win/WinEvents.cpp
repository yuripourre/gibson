#include "WinEvents.h"

namespace Gibson
{
    namespace
    {
        constexpr DWORD Flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;

        struct Range
        {
            DWORD first, last;
        };

        constexpr Range Ranges[] = {
            {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
            {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
            {EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH},
            {EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE},
            {EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE},
            {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
        };
    }

    WinEvents& WinEvents::Get()
    {
        static WinEvents events;
        return events;
    }

    int WinEvents::Subscribe(Handler handler)
    {
        const int id = m_next++;
        m_handlers[id] = std::move(handler);
        if (m_hooks.empty())
        {
            Install();
        }
        return id;
    }

    void WinEvents::Unsubscribe(int id)
    {
        m_handlers.erase(id);
        if (m_handlers.empty())
        {
            Remove();
        }
    }

    void WinEvents::FollowForeground(bool follow)
    {
        m_following += follow ? 1 : -1;
        if (m_following > 0)
        {
            FollowApp(GetForegroundWindow());
        }
        else if (m_location != nullptr)
        {
            UnhookWinEvent(m_location);
            m_location = nullptr;
            m_locationPid = 0;
        }
    }

    void WinEvents::Install()
    {
        for (const Range& range : Ranges)
        {
            if (HWINEVENTHOOK hook = SetWinEventHook(range.first, range.last, nullptr, OnEvent, 0, 0, Flags))
            {
                m_hooks.push_back(hook);
            }
        }
    }

    void WinEvents::Remove()
    {
        for (const HWINEVENTHOOK hook : m_hooks)
        {
            UnhookWinEvent(hook);
        }
        m_hooks.clear();
    }

    void WinEvents::FollowApp(HWND foreground)
    {
        DWORD pid = 0;
        if (foreground != nullptr)
        {
            GetWindowThreadProcessId(foreground, &pid);
        }
        if (pid == m_locationPid && m_location != nullptr)
        {
            return;
        }
        if (m_location != nullptr)
        {
            UnhookWinEvent(m_location);
            m_location = nullptr;
        }
        m_locationPid = pid;
        if (pid != 0 && pid != GetCurrentProcessId())
        {
            m_location = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, OnEvent, pid, 0, Flags);
        }
    }

    void CALLBACK WinEvents::OnEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD)
    {
        if (event == EVENT_SYSTEM_DESKTOPSWITCH)
        {
            Get().Dispatch(event, nullptr);
            return;
        }
        // Only whole top-level windows; not their parts, the caret or the cursor.
        if (window == nullptr || object != OBJID_WINDOW || child != CHILDID_SELF || GetAncestor(window, GA_ROOT) != window)
        {
            return;
        }
        WinEvents& events = Get();
        if (event == EVENT_SYSTEM_FOREGROUND && events.m_following > 0)
        {
            events.FollowApp(window);
        }
        events.Dispatch(event, window);
    }

    void WinEvents::Dispatch(DWORD event, HWND window)
    {
        // A handler may subscribe or unsubscribe.
        std::vector<Handler> handlers;
        handlers.reserve(m_handlers.size());
        for (const auto& [id, handler] : m_handlers)
        {
            handlers.push_back(handler);
        }
        for (const Handler& handler : handlers)
        {
            handler(event, window);
        }
    }
}
