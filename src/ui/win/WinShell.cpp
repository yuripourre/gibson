#include "WinShell.h"

#include "WinEvents.h"
#include "win/TopWindows.h"

#include <glib.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#include "WinPort.h"

#include <algorithm>
#include <iostream>
#include <map>
#include <memory>

namespace Gibson::WinShell
{
    namespace
    {
        constexpr guint ChangedDebounceMs = 150;

        HWND Handle(uint64_t id)
        {
            return reinterpret_cast<HWND>(static_cast<uintptr_t>(id));
        }

        // Windows focused lately, newest first; the rest keep the z-order.
        class Recent
        {
        public:
            static Recent& Get()
            {
                static Recent recent;
                return recent;
            }

            // Newest first: what was focused, then everything else as stacked.
            void Order(std::vector<TopWindow>& windows)
            {
                m_order.erase(std::remove_if(m_order.begin(), m_order.end(), [](HWND window) { return !IsWindow(window); }), m_order.end());
                const auto rank = [&](HWND window) {
                    const auto found = std::find(m_order.begin(), m_order.end(), window);
                    return found == m_order.end() ? m_order.size() : static_cast<size_t>(found - m_order.begin());
                };
                std::stable_sort(windows.begin(), windows.end(), [&](const TopWindow& a, const TopWindow& b) { return rank(a.hwnd) < rank(b.hwnd); });
            }

            void Follow()
            {
                if (m_subscription == 0)
                {
                    m_subscription = WinEvents::Get().Subscribe([this](DWORD event, HWND window) {
                        if (event == EVENT_SYSTEM_FOREGROUND && window != nullptr)
                        {
                            m_order.erase(std::remove(m_order.begin(), m_order.end(), window), m_order.end());
                            m_order.insert(m_order.begin(), window);
                        }
                    });
                }
            }

        private:
            std::vector<HWND> m_order;
            int m_subscription{};
        };

        // Which virtual desktop a cloaked window is on; null when COM cannot say.
        IVirtualDesktopManager* Desktops()
        {
            static IVirtualDesktopManager* manager = []() -> IVirtualDesktopManager* {
                // GTK has made the main thread a single-threaded apartment already; this joins it.
                CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                IVirtualDesktopManager* found = nullptr;
                if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_IVirtualDesktopManager, reinterpret_cast<void**>(&found))))
                {
                    return nullptr;
                }
                return found;
            }();
            return manager;
        }

        // The listed windows, newest first, with their programs.
        std::vector<TopWindow> Listed()
        {
            std::vector<TopWindow> windows = ReadTopWindows();
            IVirtualDesktopManager* desktops = Desktops();
            for (TopWindow& window : windows)
            {
                if (window.facts.cloakedByShell && desktops != nullptr)
                {
                    BOOL here = TRUE;
                    window.facts.onOtherDesktop = SUCCEEDED(desktops->IsWindowOnCurrentVirtualDesktop(window.hwnd, &here)) && !here;
                }
            }
            windows.erase(std::remove_if(windows.begin(), windows.end(),
                              [](const TopWindow& window) { return window.pid == 0 || !ListedAsOpen(window.facts); }),
                windows.end());
            Recent::Get().Follow();
            Recent::Get().Order(windows);
            return windows;
        }

        // Programs by app id, from the windows seen last, to start one again.
        std::map<std::string, std::string>& Programs()
        {
            static std::map<std::string, std::string> programs;
            return programs;
        }

        std::string AppIdOf(const TopWindow& window)
        {
            const std::string program = ProcessImagePath(window.pid);
            if (program.empty())
            {
                return {};
            }
            std::string id = AppIdFromExePath(program);
            Programs()[id] = program;
            return id;
        }

        void Raise(HWND window)
        {
            if (IsIconic(window))
            {
                ShowWindowAsync(window, SW_RESTORE);
            }
            // Allowed: Gibson has just been clicked, so it is in front.
            if (!SetForegroundWindow(window))
            {
                std::cerr << "cannot focus window " << reinterpret_cast<uintptr_t>(window) << " (Windows refused)" << std::endl;
            }
        }
    }

    std::vector<OpenWindow> OpenWindows()
    {
        const HWND focused = GetForegroundWindow();
        std::vector<OpenWindow> open;
        std::map<DWORD, std::string> ids;
        for (const TopWindow& window : Listed())
        {
            auto known = ids.find(window.pid);
            if (known == ids.end())
            {
                known = ids.emplace(window.pid, AppIdOf(window)).first;
            }
            open.push_back({static_cast<uint64_t>(reinterpret_cast<uintptr_t>(window.hwnd)), window.title, known->second, window.hwnd == focused,
                window.facts.minimized});
        }
        return open;
    }

    void FocusWindow(uint64_t id)
    {
        const HWND window = Handle(id);
        if (id == 0 || !IsWindow(window))
        {
            return;
        }
        Raise(window);
    }

    void FocusApp(const std::string& appId)
    {
        if (appId.empty())
        {
            return;
        }
        for (const OpenWindow& window : OpenWindows())
        {
            if (window.appId == appId)
            {
                Raise(Handle(window.id));
                return;
            }
        }
        const auto program = Programs().find(appId);
        if (program == Programs().end())
        {
            std::cerr << "cannot start " << appId << ": its program is not known" << std::endl;
            return;
        }
        const std::wstring path = Widen(program->second);
        SHELLEXECUTEINFOW start{};
        start.cbSize = sizeof(start);
        start.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        start.lpVerb = L"open";
        start.lpFile = path.c_str();
        start.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&start))
        {
            std::cerr << "cannot start " << program->second << std::endl;
        }
    }

    void ShowDesktop()
    {
        for (const TopWindow& window : Listed())
        {
            if (ShowDesktopMinimizes(window.facts))
            {
                // Without activating: Gibson stays in front, as the desktop does.
                ShowWindowAsync(window.hwnd, SW_SHOWMINNOACTIVE);
            }
        }
    }

    namespace
    {
        struct Watch
        {
            std::function<void()> changed;
            int subscription{};
            guint pending{};
        };

        std::map<int, std::unique_ptr<Watch>>& Watches()
        {
            static std::map<int, std::unique_ptr<Watch>> watches;
            return watches;
        }
    }

    int WatchWindows(std::function<void()> changed)
    {
        auto watch = std::make_unique<Watch>();
        watch->changed = std::move(changed);
        Watch* raw = watch.get();
        raw->subscription = WinEvents::Get().Subscribe([raw](DWORD, HWND) {
            if (raw->pending != 0)
            {
                return;
            }
            raw->pending = g_timeout_add(ChangedDebounceMs,
                [](gpointer data) -> gboolean {
                    auto* watch = static_cast<Watch*>(data);
                    watch->pending = 0;
                    watch->changed();
                    return G_SOURCE_REMOVE;
                },
                raw);
        });
        const int id = raw->subscription;
        Watches()[id] = std::move(watch);
        return id;
    }

    void StopWatching(int id)
    {
        const auto found = Watches().find(id);
        if (found == Watches().end())
        {
            return;
        }
        WinEvents::Get().Unsubscribe(found->second->subscription);
        if (found->second->pending != 0)
        {
            g_source_remove(found->second->pending);
        }
        Watches().erase(found);
    }
}
