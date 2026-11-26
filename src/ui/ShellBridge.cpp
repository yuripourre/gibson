#include "ShellBridge.h"

#ifdef _WIN32
#include "win/TrayNotifier.h"
#include "win/WinShell.h"
#endif

#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        // The GNOME Shell extension's interface (extension/extension.js).
        constexpr const char* ShellBusName = "org.gnome.Shell";
        constexpr const char* ShellPath = "/io/github/yuripourre/Gibson/Shell";
        constexpr const char* ShellInterface = "io.github.yuripourre.Gibson.Shell";

        // `error` is null on success, `reply` null on failure.
        using Reply = std::function<void(GVariant* reply, const char* error)>;

#ifdef _WIN32
        // Answers on the main loop, as the D-Bus calls do.
        void Later(std::function<void()> work)
        {
            g_idle_add_full(G_PRIORITY_DEFAULT_IDLE,
                [](gpointer data) -> gboolean {
                    (*static_cast<std::function<void()>*>(data))();
                    return G_SOURCE_REMOVE;
                },
                new std::function<void()>{std::move(work)}, [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
        }
#endif

        void CallShell(const char* method, GVariant* parameters, Reply reply)
        {
#ifdef _WIN32
            (void)method;
            if (parameters)
            {
                g_variant_unref(g_variant_ref_sink(parameters));
            }
            reply(nullptr, "no shell");
            return;
#else
            g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
            if (bus == nullptr)
            {
                if (parameters)
                {
                    g_variant_unref(g_variant_ref_sink(parameters));
                }
                reply(nullptr, "no session bus");
                return;
            }
            g_dbus_connection_call(bus, ShellBusName, ShellPath, ShellInterface, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, -1,
                nullptr,
                [](GObject* source, GAsyncResult* result, gpointer data) {
                    std::unique_ptr<Reply> reply{static_cast<Reply*>(data)};
                    g_autoptr(GError) error = nullptr;
                    g_autoptr(GVariant) ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
                    (*reply)(ret, error ? error->message : nullptr);
                },
                new Reply{std::move(reply)});
#endif
        }

        constexpr const char* HeadlessUnit = "gibson-headless.service";

        // Runs systemctl --user. `stdoutText` is filled when asked (the caller frees it).
        bool RunSystemctl(const std::vector<const char*>& args, char** stdoutText)
        {
            std::vector<const char*> argv{"systemctl", "--user"};
            argv.insert(argv.end(), args.begin(), args.end());
            argv.push_back(nullptr);
            g_autoptr(GError) error = nullptr;
            const auto flags = static_cast<GSubprocessFlags>(
                (stdoutText != nullptr ? G_SUBPROCESS_FLAGS_STDOUT_PIPE : G_SUBPROCESS_FLAGS_STDOUT_SILENCE) | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
            g_autoptr(GSubprocess) process = g_subprocess_newv(argv.data(), flags, &error);
            if (process == nullptr)
            {
                std::cerr << "cannot run systemctl: " << (error ? error->message : "unknown") << std::endl;
                return false;
            }
            if (stdoutText != nullptr)
            {
                if (!g_subprocess_communicate_utf8(process, nullptr, nullptr, stdoutText, nullptr, &error))
                {
                    std::cerr << "systemctl --user: " << (error ? error->message : "failed") << std::endl;
                    return false;
                }
                return g_subprocess_get_successful(process);
            }
            if (!g_subprocess_wait_check(process, nullptr, &error))
            {
                std::cerr << "systemctl --user: " << (error ? error->message : "failed") << std::endl;
                return false;
            }
            return true;
        }

        bool HeadlessUnitLoaded()
        {
            g_autofree char* state = nullptr;
            if (!RunSystemctl({"show", "-p", "LoadState", "--value", HeadlessUnit}, &state) || state == nullptr)
            {
                return false;
            }
            return g_strcmp0(g_strstrip(state), "loaded") == 0;
        }
    }

    void ShowDesktop()
    {
#ifdef _WIN32
        WinShell::ShowDesktop();
        return;
#endif
        CallShell("ShowDesktop", nullptr, [](GVariant*, const char* error) {
            if (error)
            {
                std::cerr << "show desktop failed (is the extension enabled?): " << error << std::endl;
            }
        });
    }

    std::vector<OpenWindow> WindowsFromReply(GVariant* reply)
    {
        std::vector<OpenWindow> windows;
        if (reply == nullptr || !g_variant_is_of_type(reply, G_VARIANT_TYPE("(a(tssbb))")))
        {
            return windows;
        }
        g_autoptr(GVariantIter) iter = nullptr;
        g_variant_get(reply, "(a(tssbb))", &iter);
        guint64 id = 0;
        const char* title = nullptr;
        const char* appId = nullptr;
        gboolean focused = FALSE, minimized = FALSE;
        while (g_variant_iter_next(iter, "(t&s&sbb)", &id, &title, &appId, &focused, &minimized))
        {
            windows.push_back({id, title, appId, focused != FALSE, minimized != FALSE});
        }
        return windows;
    }

    void ListWindows(std::function<void(std::optional<std::vector<OpenWindow>>)> done)
    {
#ifdef _WIN32
        Later([done = std::move(done)]() { done(WinShell::OpenWindows()); });
        return;
#endif
        CallShell("ListWindows", nullptr, [done = std::move(done)](GVariant* reply, const char* error) {
            if (error)
            {
                std::cerr << "cannot see the open windows (" << error << "); the extension that can is loaded at the next login" << std::endl;
                done(std::nullopt);
                return;
            }
            done(WindowsFromReply(reply));
        });
    }

    void FocusWindow(uint64_t id)
    {
        if (id == 0)
        {
            return;
        }
#ifdef _WIN32
        WinShell::FocusWindow(id);
        return;
#endif
        CallShell("FocusWindow", g_variant_new("(t)", static_cast<guint64>(id)), [id](GVariant*, const char* error) {
            if (error)
            {
                std::cerr << "cannot focus window " << id << ": " << error << std::endl;
            }
        });
    }

    void FocusApp(const std::string& desktopId)
    {
        if (desktopId.empty())
        {
            return;
        }
#ifdef _WIN32
        WinShell::FocusApp(desktopId);
        return;
#endif
        CallShell("FocusApp", g_variant_new("(s)", desktopId.c_str()), [desktopId](GVariant*, const char* error) {
            if (error)
            {
                std::cerr << "cannot focus app " << desktopId << ": " << error << std::endl;
            }
        });
    }

    WindowWatch::~WindowWatch()
    {
#ifdef _WIN32
        if (m_watch != 0)
        {
            WinShell::StopWatching(m_watch);
        }
#endif
        if (m_bus && m_subscription)
        {
            g_dbus_connection_signal_unsubscribe(m_bus, m_subscription);
        }
        g_clear_object(&m_bus);
    }

    void WindowWatch::Start(std::function<void()> changed)
    {
#ifdef _WIN32
        m_watch = WinShell::WatchWindows(std::move(changed));
        return;
#endif
        m_changed = std::move(changed);
        m_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (m_bus == nullptr)
        {
            return;
        }
        m_subscription = g_dbus_connection_signal_subscribe(m_bus, ShellBusName, ShellInterface, "WindowsChanged", ShellPath, nullptr,
            G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant*, gpointer data) {
                static_cast<WindowWatch*>(data)->m_changed();
            },
            this, nullptr);
    }

    void Notify(const std::string& title, const std::string& body, const std::vector<std::string>& actions,
        std::function<void(bool, uint32_t)> done)
    {
#ifdef _WIN32
        // A balloon says it happened; one with buttons is answered in Gibson's
        // own window, which a false `shown` opens.
        static uint32_t next = 1;
        TrayNotifier* tray = TrayNotifier::Current();
        const bool shown = tray != nullptr && tray->Show(title, body) && actions.empty();
        const uint32_t id = shown ? next++ : 0;
        Later([done = std::move(done), shown, id]() { done(shown, id); });
        return;
#endif
        GVariantBuilder list;
        g_variant_builder_init(&list, G_VARIANT_TYPE("as"));
        for (const std::string& item : actions)
        {
            g_variant_builder_add(&list, "s", item.c_str());
        }
        CallShell("Notify", g_variant_new("(ssas)", title.c_str(), body.c_str(), &list), [done = std::move(done)](GVariant* reply, const char* error) {
            if (error || reply == nullptr || !g_variant_is_of_type(reply, G_VARIANT_TYPE("(u)")))
            {
                done(false, 0);
                return;
            }
            guint id = 0;
            g_variant_get(reply, "(u)", &id);
            done(true, id);
        });
    }

    void SetHeadlessOnly(bool on, std::function<void(bool)> done)
    {
#ifdef _WIN32
        (void)on;
        Later([done = std::move(done)]() { done(false); });
        return;
#endif
        CallShell("SetHeadlessOnly", g_variant_new("(b)", on ? TRUE : FALSE), [done = std::move(done)](GVariant*, const char* error) {
            if (error)
            {
                std::cerr << "cannot set headless-only (" << error << "); the extension that can is loaded at the next login" << std::endl;
            }
            done(error == nullptr);
        });
    }

    bool HeadlessUserService(bool start)
    {
#ifdef _WIN32
        (void)start;
        return false;
#else
        if (start && !HeadlessUnitLoaded())
        {
            std::cerr << HeadlessUnit << " is not installed (run make install-headless once)" << std::endl;
            return false;
        }
        const bool ran = RunSystemctl({start ? "start" : "stop", HeadlessUnit}, nullptr);
        if (!ran && start)
        {
            // The desktop still holds the share lock, so the service exits and retries.
            std::cerr << "gibson-headless did not stay up; it retries once this desktop quits" << std::endl;
            return true;
        }
        return ran;
#endif
    }

    void UpdateNotification(uint32_t id, const std::string& title, const std::string& body, std::function<void(bool)> done)
    {
#ifdef _WIN32
        // A balloon cannot change; the outcome comes as a new one.
        (void)id;
        (void)title;
        (void)body;
        if (done)
        {
            Later([done = std::move(done)]() { done(false); });
        }
        return;
#endif
        CallShell("UpdateNotification", g_variant_new("(uss)", static_cast<guint32>(id), title.c_str(), body.c_str()),
            [done = std::move(done)](GVariant* reply, const char* error) {
                gboolean updated = FALSE;
                if (!error && reply != nullptr && g_variant_is_of_type(reply, G_VARIANT_TYPE("(b)")))
                {
                    g_variant_get(reply, "(b)", &updated);
                }
                if (done)
                {
                    done(updated != FALSE);
                }
            });
    }

    NotificationWatch::~NotificationWatch()
    {
        if (m_bus && m_subscription)
        {
            g_dbus_connection_signal_unsubscribe(m_bus, m_subscription);
        }
        g_clear_object(&m_bus);
    }

    void NotificationWatch::Start(std::function<void(uint32_t, const std::string&)> chosen)
    {
#ifdef _WIN32
        (void)chosen;
        return;
#endif
        m_chosen = std::move(chosen);
        m_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (m_bus == nullptr)
        {
            return;
        }
        m_subscription = g_dbus_connection_signal_subscribe(m_bus, ShellBusName, ShellInterface, "NotificationAction", ShellPath, nullptr,
            G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant* parameters, gpointer data) {
                guint id = 0;
                const char* action = nullptr;
                g_variant_get(parameters, "(u&s)", &id, &action);
                static_cast<NotificationWatch*>(data)->m_chosen(id, action);
            },
            this, nullptr);
    }
}
