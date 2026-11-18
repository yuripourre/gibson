#include "TrayNotifier.h"

#include "WinPort.h"

#include <shellapi.h>

#include <cwchar>
#include <iterator>

namespace Gibson
{
    namespace
    {
        constexpr const wchar_t* ClassName = L"GibsonTray";
        constexpr UINT Callback = WM_APP + 1;
        constexpr UINT IconId = 1;
        constexpr UINT_PTR RemoveTimer = 1;
        // Gone by then even when Windows never says the balloon closed.
        constexpr UINT RemoveAfterMs = 30000;

        TrayNotifier* g_current = nullptr;

        void CopyText(wchar_t* to, size_t room, const std::string& text)
        {
            const std::wstring wide = Widen(text);
            wcsncpy(to, wide.c_str(), room - 1);
            to[room - 1] = L'\0';
        }
    }

    TrayNotifier::TrayNotifier(std::function<void()> clicked)
        : m_clicked{std::move(clicked)}
    {
        WNDCLASSEXW type{};
        type.cbSize = sizeof(type);
        type.lpfnWndProc = Proc;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = ClassName;
        RegisterClassExW(&type);
        // A hidden top-level window: a message-only one would miss
        // TaskbarCreated, which Explorer broadcasts when it starts again.
        m_window = CreateWindowExW(WS_EX_TOOLWINDOW, ClassName, L"Gibson", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, this);
        m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        g_current = this;
    }

    TrayNotifier::~TrayNotifier()
    {
        if (g_current == this)
        {
            g_current = nullptr;
        }
        Remove();
        if (m_window != nullptr)
        {
            DestroyWindow(m_window);
        }
    }

    TrayNotifier* TrayNotifier::Current()
    {
        return g_current;
    }

    bool TrayNotifier::Show(const std::string& title, const std::string& body)
    {
        if (m_window == nullptr)
        {
            return false;
        }
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = m_window;
        icon.uID = IconId;
        icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_INFO | NIF_SHOWTIP;
        icon.uCallbackMessage = Callback;
        icon.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
        CopyText(icon.szTip, std::size(icon.szTip), "Gibson");
        CopyText(icon.szInfoTitle, std::size(icon.szInfoTitle), title);
        CopyText(icon.szInfo, std::size(icon.szInfo), body.empty() ? title : body);
        icon.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        if (!m_added)
        {
            if (!Shell_NotifyIconW(NIM_ADD, &icon))
            {
                return false;
            }
            m_added = true;
            icon.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &icon);
        }
        else if (!Shell_NotifyIconW(NIM_MODIFY, &icon))
        {
            return false;
        }
        SetTimer(m_window, RemoveTimer, RemoveAfterMs, nullptr);
        return true;
    }

    void TrayNotifier::Remove()
    {
        if (!m_added)
        {
            return;
        }
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = m_window;
        icon.uID = IconId;
        Shell_NotifyIconW(NIM_DELETE, &icon);
        m_added = false;
        KillTimer(m_window, RemoveTimer);
    }

    LRESULT CALLBACK TrayNotifier::Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<TrayNotifier*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self == nullptr)
        {
            return DefWindowProcW(window, message, wParam, lParam);
        }
        if (message == Callback)
        {
            switch (LOWORD(lParam))
            {
            case NIN_BALLOONUSERCLICK:
                self->Remove();
                if (self->m_clicked)
                {
                    self->m_clicked();
                }
                break;
            case NIN_BALLOONTIMEOUT:
            case NIN_BALLOONHIDE:
                self->Remove();
                break;
            default:
                break;
            }
            return 0;
        }
        if (message == WM_TIMER && wParam == RemoveTimer)
        {
            self->Remove();
            return 0;
        }
        // Explorer started again: the icon it had is gone.
        if (message == self->m_taskbarCreated)
        {
            self->m_added = false;
            KillTimer(window, RemoveTimer);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}
