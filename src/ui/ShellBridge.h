#pragma once

// What only GNOME Shell may do for a Wayland client, asked of the Gibson
// extension over D-Bus (extension/extension.js): clearing the desktop, and
// seeing and focusing the windows that are open.

#include "OpenWindows.h"

#include <gio/gio.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace Gibson
{
    // Minimizes the workspace's windows, like clicking a wallpaper.
    void ShowDesktop();

    // The extension's ListWindows answer, "(a(tssbb))": id, title, app id,
    // focused, minimized for each window, most recently used first.
    std::vector<OpenWindow> WindowsFromReply(GVariant* reply);

    // The open windows, or nullopt when the shell cannot say (the extension
    // that knows how is not loaded yet: it is after the next login).
    void ListWindows(std::function<void(std::optional<std::vector<OpenWindow>>)> done);

    // Raises and focuses that window; nothing else is opened or started.
    void FocusWindow(uint64_t id);

    // Calls `changed` whenever windows open, close, change title or focus.
    class WindowWatch
    {
    public:
        WindowWatch() = default;
        ~WindowWatch();
        WindowWatch(const WindowWatch&) = delete;
        WindowWatch& operator=(const WindowWatch&) = delete;

        void Start(std::function<void()> changed);

    private:
        GDBusConnection* m_bus{};
        guint m_subscription{};
        std::function<void()> m_changed;
    };
}
