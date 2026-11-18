#include "SleepWatch.h"

#ifndef _WIN32
#include <gio/gunixfdlist.h>
#include <unistd.h>
#else
#include <windows.h>
#include <powrprof.h>

#include <utility>

// MinGW's headers name the window and service forms of this registration, not the callback form.
#ifndef DEVICE_NOTIFY_CALLBACK
#define DEVICE_NOTIFY_CALLBACK 2
typedef ULONG(CALLBACK* DeviceNotifyRoutine)(PVOID context, ULONG type, PVOID setting);
struct DeviceNotifyParameters
{
    DeviceNotifyRoutine Callback;
    PVOID Context;
};
#else
using DeviceNotifyParameters = DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS;
#endif
#endif

namespace Gibson
{
    void DeliverSleep(SleepWatch* self, bool starting)
    {
        self->OnPrepare(starting);
    }

#ifdef _WIN32
    namespace
    {
        ULONG CALLBACK OnPower(PVOID context, ULONG type, PVOID)
        {
            if (type != PBT_APMSUSPEND && type != PBT_APMRESUMESUSPEND)
            {
                return ERROR_SUCCESS;
            }
            const bool starting = type == PBT_APMSUSPEND;
            g_idle_add(
                [](gpointer data) -> gboolean {
                    auto* pending = static_cast<std::pair<SleepWatch*, bool>*>(data);
                    DeliverSleep(pending->first, pending->second);
                    delete pending;
                    return G_SOURCE_REMOVE;
                },
                new std::pair<SleepWatch*, bool>(static_cast<SleepWatch*>(context), starting));
            return ERROR_SUCCESS;
        }
    }
#endif

    namespace
    {
        constexpr const char* LoginBus = "org.freedesktop.login1";
        constexpr const char* LoginPath = "/org/freedesktop/login1";
        constexpr const char* LoginManager = "org.freedesktop.login1.Manager";
    }

    SleepWatch::~SleepWatch()
    {
#ifdef _WIN32
        if (m_power != nullptr)
        {
            PowerUnregisterSuspendResumeNotification(m_power);
            m_power = nullptr;
        }
        return;
#else
        if (m_cancel != nullptr)
        {
            g_cancellable_cancel(m_cancel);
            g_object_unref(m_cancel);
        }
        if (m_system != nullptr)
        {
            if (m_subscription != 0)
            {
                g_dbus_connection_signal_unsubscribe(m_system, m_subscription);
            }
            g_object_unref(m_system);
        }
        if (m_lock >= 0)
        {
            close(m_lock);
        }
#endif
    }

    void SleepWatch::Start()
    {
#ifdef _WIN32
        DeviceNotifyParameters parameters{};
        parameters.Callback = OnPower;
        parameters.Context = this;
        PowerRegisterSuspendResumeNotification(DEVICE_NOTIFY_CALLBACK, &parameters, &m_power);
        return;
#else
        g_autoptr(GError) error = nullptr;
        m_system = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
        if (m_system == nullptr)
        {
            return;
        }
        m_cancel = g_cancellable_new();
        m_subscription = g_dbus_connection_signal_subscribe(
            m_system, LoginBus, LoginManager, "PrepareForSleep", LoginPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
            [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant* parameters, gpointer data) {
                gboolean starting = FALSE;
                g_variant_get(parameters, "(b)", &starting);
                static_cast<SleepWatch*>(data)->OnPrepare(starting);
            },
            this, nullptr);
        TakeLock();
#endif
    }

#ifndef _WIN32
    void SleepWatch::TakeLock()
    {
        if (m_system == nullptr || m_lock >= 0)
        {
            return;
        }
        g_dbus_connection_call_with_unix_fd_list(
            m_system, LoginBus, LoginPath, LoginManager, "Inhibit",
            g_variant_new("(ssss)", "sleep", "Gibson", "Tell the other computers this one is going to sleep", "delay"), G_VARIANT_TYPE("(h)"),
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, m_cancel,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                g_autoptr(GError) error = nullptr;
                g_autoptr(GUnixFDList) list = nullptr;
                g_autoptr(GVariant) reply = g_dbus_connection_call_with_unix_fd_list_finish(G_DBUS_CONNECTION(source), &list, result, &error);
                if (reply == nullptr || (error != nullptr && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)))
                {
                    return;
                }
                gint index = 0;
                g_variant_get(reply, "(h)", &index);
                auto* self = static_cast<SleepWatch*>(data);
                const int fd = g_unix_fd_list_get(list, index, nullptr);
                if (self->m_lock >= 0)
                {
                    close(fd);
                }
                else
                {
                    self->m_lock = fd;
                }
            },
            this);
    }
#endif

    void SleepWatch::OnPrepare(bool starting)
    {
        if (starting)
        {
            m_changed(true);
#ifndef _WIN32
            if (m_lock >= 0)
            {
                // Letting go lets the machine sleep.
                close(m_lock);
                m_lock = -1;
            }
#endif
            return;
        }
#ifndef _WIN32
        TakeLock();
#endif
        m_changed(false);
    }
}
