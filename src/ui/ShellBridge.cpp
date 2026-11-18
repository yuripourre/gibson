#include "ShellBridge.h"

#include <iostream>
#include <memory>
#include <string>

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

        void CallShell(const char* method, GVariant* parameters, Reply reply)
        {
#ifdef _WIN32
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
    }

    void ShowDesktop()
    {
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
        CallShell("FocusApp", g_variant_new("(s)", desktopId.c_str()), [desktopId](GVariant*, const char* error) {
            if (error)
            {
                std::cerr << "cannot focus app " << desktopId << ": " << error << std::endl;
            }
        });
    }

    WindowWatch::~WindowWatch()
    {
        if (m_bus && m_subscription)
        {
            g_dbus_connection_signal_unsubscribe(m_bus, m_subscription);
        }
        g_clear_object(&m_bus);
    }

    void WindowWatch::Start(std::function<void()> changed)
    {
#ifdef _WIN32
        (void)changed;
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

    void UpdateNotification(uint32_t id, const std::string& title, const std::string& body, std::function<void(bool)> done)
    {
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
