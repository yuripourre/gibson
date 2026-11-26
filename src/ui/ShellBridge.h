#pragma once

// What only GNOME Shell may do for a Wayland client, asked of the Gibson
// extension over D-Bus (extension/extension.js): clearing the desktop, and
// seeing and focusing the windows that are open. On Windows, Gibson does
// these itself (src/ui/win/WinShell, TrayNotifier).

#include "OpenWindows.h"

#include <gio/gio.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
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

    // Raises a window of that desktop app, or starts it when none is open.
    void FocusApp(const std::string& desktopId);

    // A notification from the shell with buttons (`actions` are id and label
    // pairs). `done` gets true when it was shown, false when the shell cannot
    // (the extension that can is loaded at the next login), so the caller can
    // fall back to a window. Returns through `shown` the notification's id.
    void Notify(const std::string& title, const std::string& body, const std::vector<std::string>& actions, std::function<void(bool shown, uint32_t id)> done);

    // Changes a shown notification's text in place. `done` gets false when the
    // shell cannot (it is gone, or the extension predates UpdateNotification).
    void UpdateNotification(uint32_t id, const std::string& title, const std::string& body, std::function<void(bool updated)> done);

    // Asks the extension to leave the desktop down (`on`) or to launch it again.
    // `done` gets false when the shell cannot (the extension that knows this is
    // loaded at the next login).
    void SetHeadlessOnly(bool on, std::function<void(bool accepted)> done);

    // Turns the Gibson GNOME extension off or on. Off stops it from relaunching
    // the desktop and drops its cover, which an extension loaded before
    // SetHeadlessOnly can do. On brings the desktop back (`gibson --desktop`).
    bool SetDesktopExtensionEnabled(bool enabled);

    // `systemctl --user start` or `stop` of gibson-headless.service. Starting
    // writes and enables that user service from the gibson-headless installed
    // beside the desktop, when it is not there yet. A start that exits because
    // this desktop still holds the share lock still counts, and the unit retries
    // once this process quits. Stopping is false when systemctl cannot.
    // `failure` receives the reason when starting or stopping does not succeed.
    bool HeadlessUserService(bool start, std::string* failure = nullptr);

    // Calls `chosen` when a button of a notification is pressed.
    class NotificationWatch
    {
    public:
        NotificationWatch() = default;
        ~NotificationWatch();
        NotificationWatch(const NotificationWatch&) = delete;
        NotificationWatch& operator=(const NotificationWatch&) = delete;

        void Start(std::function<void(uint32_t id, const std::string& action)> chosen);

    private:
        GDBusConnection* m_bus{};
        guint m_subscription{};
        std::function<void(uint32_t, const std::string&)> m_chosen;
    };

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
#ifdef _WIN32
        // Windows has no shell to ask: WinShell watches the windows itself.
        int m_watch{};
#endif
    };
}
