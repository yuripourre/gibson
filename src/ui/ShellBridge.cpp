#include "ShellBridge.h"

#include "ExePath.h"

#include <glib/gstdio.h>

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
        // `failure` receives systemctl's own error text when it does not succeed.
        bool RunSystemctl(const std::vector<const char*>& args, char** stdoutText, std::string* failure)
        {
            std::vector<const char*> argv{"systemctl", "--user"};
            argv.insert(argv.end(), args.begin(), args.end());
            argv.push_back(nullptr);
            g_autoptr(GError) error = nullptr;
            const auto flags = static_cast<GSubprocessFlags>(
                (stdoutText != nullptr ? G_SUBPROCESS_FLAGS_STDOUT_PIPE : G_SUBPROCESS_FLAGS_STDOUT_SILENCE) | G_SUBPROCESS_FLAGS_STDERR_PIPE);
            g_autoptr(GSubprocess) process = g_subprocess_newv(argv.data(), flags, &error);
            if (process == nullptr)
            {
                if (failure)
                {
                    *failure = error ? error->message : "cannot run systemctl";
                }
                std::cerr << "cannot run systemctl: " << (error ? error->message : "unknown") << std::endl;
                return false;
            }
            g_autofree char* stderrText = nullptr;
            if (!g_subprocess_communicate_utf8(process, nullptr, nullptr, stdoutText, &stderrText, &error))
            {
                if (failure)
                {
                    *failure = error ? error->message : "systemctl failed";
                }
                std::cerr << "systemctl --user: " << (error ? error->message : "failed") << std::endl;
                return false;
            }
            if (g_subprocess_get_successful(process))
            {
                return true;
            }
            const char* detail = stderrText != nullptr && stderrText[0] != '\0' ? g_strstrip(stderrText) : "systemctl failed";
            if (failure)
            {
                *failure = detail;
            }
            std::cerr << "systemctl --user: " << detail << std::endl;
            return false;
        }

        bool HeadlessUnitLoaded()
        {
            g_autofree char* state = nullptr;
            if (!RunSystemctl({"show", "-p", "LoadState", "--value", HeadlessUnit}, &state, nullptr) || state == nullptr)
            {
                return false;
            }
            return g_strcmp0(g_strstrip(state), "loaded") == 0;
        }

        // The headless program installed with the desktop: beside this binary, else on PATH.
        std::string HeadlessBinary()
        {
            const std::string exe = ExecutablePath();
            const size_t slash = exe.rfind('/');
            if (slash != std::string::npos)
            {
                const std::string beside = exe.substr(0, slash) + "/gibson-headless";
                if (g_file_test(beside.c_str(), G_FILE_TEST_IS_EXECUTABLE))
                {
                    return beside;
                }
            }
            g_autofree char* found = g_find_program_in_path("gibson-headless");
            if (found != nullptr)
            {
                return found;
            }
            return {};
        }

        // Same unit as data/systemd/gibson-headless.service.in. The desktop writes it
        // when Run Headless Only is chosen and make install-headless was never run.
        std::string HeadlessUnitText(const std::string& binary)
        {
            std::string quoted;
            quoted.reserve(binary.size() + 2);
            quoted += '"';
            for (const char c : binary)
            {
                if (c == '\\' || c == '"')
                {
                    quoted += '\\';
                }
                quoted += c;
            }
            quoted += '"';
            return "# Gibson without a screen. The desktop wrote this from Run Headless Only.\n"
                   "# Its log: journalctl --user -u gibson-headless -f\n"
                   "[Unit]\n"
                   "Description=Gibson without a screen: found and paired by the other Gibsons, runs what gibson.conf allows them\n"
                   "\n"
                   "[Service]\n"
                   "Type=exec\n"
                   "ExecStart=" +
                quoted +
                "\n"
                "# Back after any end but a stop: a crash, a kill (the OOM killer's too), or\n"
                "# 75, the desktop Gibson sharing here now (try again until it quits).\n"
                "Restart=always\n"
                "RestartSec=10\n"
                "# 64 and 78: wrong arguments, or sharing=false in gibson.conf: restarting will not help.\n"
                "RestartPreventExitStatus=64 78\n"
                "# Only Gibson stops: detached jobs and an update being installed outlive it,\n"
                "# as they outlive the desktop Gibson (the update is what restarts it).\n"
                "KillMode=process\n"
                "TimeoutStopSec=15\n"
                "\n"
                "[Install]\n"
                "WantedBy=default.target\n";
        }

        // True when this user can create a file in `folder` (making the folder when it is missing).
        bool DirectoryWritable(const char* folder)
        {
            if (g_mkdir_with_parents(folder, 0755) != 0)
            {
                return false;
            }
            g_autofree char* probe = g_build_filename(folder, ".gibson-write-probe", nullptr);
            if (!g_file_set_contents(probe, "", 0, nullptr))
            {
                return false;
            }
            g_unlink(probe);
            return true;
        }

        // Where a user unit can be written. ~/.config/systemd/user is the usual place, and
        // systemd also reads ~/.local/share/systemd/user. The config one is sometimes not
        // writable (here it is owned by root).
        std::string UnitFolder()
        {
            g_autofree char* config = g_build_filename(g_get_user_config_dir(), "systemd", "user", nullptr);
            if (DirectoryWritable(config))
            {
                return config;
            }
            g_autofree char* data = g_build_filename(g_get_user_data_dir(), "systemd", "user", nullptr);
            if (DirectoryWritable(data))
            {
                return data;
            }
            return {};
        }

        bool InstallHeadlessUnit(std::string* failure)
        {
            const std::string binary = HeadlessBinary();
            if (binary.empty())
            {
                if (failure)
                {
                    *failure = "gibson-headless was not found beside this Gibson.";
                }
                std::cerr << "gibson-headless was not found beside this Gibson" << std::endl;
                return false;
            }
            const std::string folder = UnitFolder();
            if (folder.empty())
            {
                if (failure)
                {
                    *failure = "There is no writable folder for a systemd user service.";
                }
                std::cerr << "no writable systemd user unit folder" << std::endl;
                return false;
            }
            g_autofree char* path = g_build_filename(folder.c_str(), HeadlessUnit, nullptr);
            const std::string text = HeadlessUnitText(binary);
            g_autoptr(GError) error = nullptr;
            if (!g_file_set_contents(path, text.c_str(), static_cast<gssize>(text.size()), &error))
            {
                if (failure)
                {
                    *failure = error ? error->message : "cannot write the user service";
                }
                std::cerr << "cannot write " << path << (error ? std::string(": ") + error->message : std::string()) << std::endl;
                return false;
            }
            // systemctl enable symlinks into ~/.config/systemd/user, which may not be
            // writable. The wants directory beside the unit is enough for it to start at login.
            g_autofree char* wants = g_build_filename(folder.c_str(), "default.target.wants", nullptr);
            g_autofree char* link = g_build_filename(wants, HeadlessUnit, nullptr);
            if (g_mkdir_with_parents(wants, 0755) != 0)
            {
                if (failure)
                {
                    *failure = std::string("cannot create ") + wants;
                }
                std::cerr << "cannot create " << wants << std::endl;
                return false;
            }
            g_autoptr(GFile) linkFile = g_file_new_for_path(link);
            g_file_delete(linkFile, nullptr, nullptr);
            g_autoptr(GError) linkError = nullptr;
            if (!g_file_make_symbolic_link(linkFile, path, nullptr, &linkError))
            {
                if (failure)
                {
                    *failure = linkError ? linkError->message : std::string("cannot enable ") + link;
                }
                std::cerr << "cannot enable " << link << (linkError ? std::string(": ") + linkError->message : std::string()) << std::endl;
                return false;
            }
            if (!RunSystemctl({"daemon-reload"}, nullptr, failure))
            {
                return false;
            }
            std::cerr << "enabled " << HeadlessUnit << " from " << binary << " in " << folder << std::endl;
            return true;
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

    bool SetDesktopExtensionEnabled(bool enabled)
    {
#ifdef _WIN32
        (void)enabled;
        return false;
#else
        constexpr const char* ExtensionUuid = "gibson@yuripourre.github.com";
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
        if (bus == nullptr)
        {
            return false;
        }
        g_autoptr(GError) error = nullptr;
        g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus, "org.gnome.Shell", "/org/gnome/Shell", "org.gnome.Shell.Extensions",
            enabled ? "EnableExtension" : "DisableExtension", g_variant_new("(s)", ExtensionUuid), G_VARIANT_TYPE("(b)"),
            G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr, &error);
        if (reply == nullptr)
        {
            std::cerr << "cannot " << (enabled ? "enable" : "disable") << " the Gibson extension: " << (error ? error->message : "no reply") << std::endl;
            return false;
        }
        gboolean ok = FALSE;
        g_variant_get(reply, "(b)", &ok);
        return ok;
#endif
    }

    bool HeadlessUserService(bool start, std::string* failure)
    {
#ifdef _WIN32
        (void)start;
        if (failure)
        {
            *failure = "Headless Gibson is not available on Windows.";
        }
        return false;
#else
        if (start && !HeadlessUnitLoaded() && !InstallHeadlessUnit(failure))
        {
            return false;
        }
        const bool ran = RunSystemctl({start ? "start" : "stop", HeadlessUnit}, nullptr, failure);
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
