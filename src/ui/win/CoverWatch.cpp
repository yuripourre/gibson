#include "CoverWatch.h"

#include "WinEvents.h"
#include "win/TopWindows.h"

#include <wtsapi32.h>

#include <iostream>
#include <string>

namespace Gibson
{
    namespace
    {
        constexpr guint SettleMs = 100;

        // The lock screen and UAC's prompt run on desktops of their own.
        bool InputOnDefaultDesktop()
        {
            HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
            if (desktop == nullptr)
            {
                return false;
            }
            wchar_t name[64]{};
            DWORD needed = 0;
            const bool named = GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof(name), &needed) != FALSE;
            CloseDesktop(desktop);
            return named && std::wstring{name} == L"Default";
        }

        bool Matters(DWORD event)
        {
            switch (event)
            {
            case EVENT_SYSTEM_FOREGROUND:
            case EVENT_SYSTEM_MINIMIZESTART:
            case EVENT_SYSTEM_MINIMIZEEND:
            case EVENT_SYSTEM_DESKTOPSWITCH:
            case EVENT_OBJECT_DESTROY:
            case EVENT_OBJECT_SHOW:
            case EVENT_OBJECT_HIDE:
            case EVENT_OBJECT_LOCATIONCHANGE:
            case EVENT_OBJECT_CLOAKED:
            case EVENT_OBJECT_UNCLOAKED:
                return true;
            default:
                return false;
            }
        }
    }

    CoverWatch::CoverWatch(HWND self, std::function<void(bool paused)> setPaused)
        : m_self{self}
        , m_setPaused{std::move(setPaused)}
    {
        m_events = WinEvents::Get().Subscribe([this](DWORD event, HWND) {
            if (Matters(event))
            {
                Schedule();
            }
        });
        WinEvents::Get().FollowForeground(true);
        m_registered = WTSRegisterSessionNotification(m_self, NOTIFY_FOR_THIS_SESSION) != FALSE;
        Schedule();
    }

    CoverWatch::~CoverWatch()
    {
        if (m_registered)
        {
            WTSUnRegisterSessionNotification(m_self);
        }
        WinEvents::Get().FollowForeground(false);
        WinEvents::Get().Unsubscribe(m_events);
        if (m_pending != 0)
        {
            g_source_remove(m_pending);
        }
    }

    void CoverWatch::OnSessionChange(WPARAM change)
    {
        switch (change)
        {
        case WTS_SESSION_LOCK: m_locked = true; break;
        case WTS_SESSION_UNLOCK: m_locked = false; break;
        case WTS_CONSOLE_DISCONNECT:
        case WTS_REMOTE_DISCONNECT: m_disconnected = true; break;
        case WTS_CONSOLE_CONNECT:
        case WTS_REMOTE_CONNECT: m_disconnected = false; break;
        default: return;
        }
        Schedule();
    }

    void CoverWatch::Schedule()
    {
        if (m_pending != 0)
        {
            return;
        }
        m_pending = g_timeout_add(SettleMs,
            [](gpointer data) -> gboolean {
                auto* self = static_cast<CoverWatch*>(data);
                self->m_pending = 0;
                self->Evaluate();
                return G_SOURCE_REMOVE;
            },
            this);
    }

    void CoverWatch::Evaluate()
    {
        const Box primary = PrimaryMonitorBox();
        // Only windows in front of Gibson can cover it: after Show Desktop a
        // maximized window is still there, but behind the desktop.
        bool covered = false;
        for (const TopWindow& window : ReadTopWindows())
        {
            if (window.hwnd == m_self)
            {
                break;
            }
            if (CoversPrimary(window.facts, primary))
            {
                covered = true;
                break;
            }
        }
        const bool paused = m_locked || m_disconnected || covered || !InputOnDefaultDesktop();
        if (m_paused == paused)
        {
            return;
        }
        m_paused = paused;
        m_setPaused(paused);
    }
}
