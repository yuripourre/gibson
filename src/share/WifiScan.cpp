#include "WifiScan.h"

#include "NeighbourParsers.h"

#include <gio/gio.h>

#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr const char* Service = "org.freedesktop.NetworkManager";
        constexpr const char* ManagerPath = "/org/freedesktop/NetworkManager";
        constexpr const char* DeviceInterface = "org.freedesktop.NetworkManager.Device";
        constexpr const char* WirelessInterface = "org.freedesktop.NetworkManager.Device.Wireless";
        constexpr const char* PointInterface = "org.freedesktop.NetworkManager.AccessPoint";
        constexpr const char* Properties = "org.freedesktop.DBus.Properties";
        constexpr guint32 WifiDeviceType = 2;
        constexpr int TimeoutMs = 2000;

        GVariant* Call(GDBusConnection* bus, const char* path, const char* interface, const char* method, GVariant* args, const char* replyType,
            GError** error)
        {
            return g_dbus_connection_call_sync(bus, Service, path, interface, method, args, replyType ? G_VARIANT_TYPE(replyType) : nullptr,
                G_DBUS_CALL_FLAGS_NONE, TimeoutMs, nullptr, error);
        }

        // One property, unwrapped from its variant; null when it cannot be read.
        GVariant* Property(GDBusConnection* bus, const char* path, const char* interface, const char* name)
        {
            g_autoptr(GVariant) reply = Call(bus, path, Properties, "Get", g_variant_new("(ss)", interface, name), "(v)", nullptr);
            if (reply == nullptr)
            {
                return nullptr;
            }
            GVariant* value = nullptr;
            g_variant_get(reply, "(v)", &value);
            return value;
        }

        std::vector<std::string> Paths(GVariant* reply)
        {
            std::vector<std::string> paths;
            g_autoptr(GVariantIter) iter = nullptr;
            g_variant_get(reply, "(ao)", &iter);
            const char* path = nullptr;
            while (g_variant_iter_next(iter, "&o", &path))
            {
                paths.emplace_back(path);
            }
            return paths;
        }

        guint32 U32(GVariant* dict, const char* key)
        {
            guint32 value = 0;
            g_variant_lookup(dict, key, "u", &value);
            return value;
        }

        AccessPoint ReadPoint(GDBusConnection* bus, const std::string& path, const std::string& active, const std::string& iface)
        {
            AccessPoint point;
            g_autoptr(GVariant) reply = Call(bus, path.c_str(), Properties, "GetAll", g_variant_new("(s)", PointInterface), "(a{sv})", nullptr);
            if (reply == nullptr)
            {
                return point;
            }
            g_autoptr(GVariant) dict = g_variant_get_child_value(reply, 0);
            if (g_autoptr(GVariant) ssid = g_variant_lookup_value(dict, "Ssid", G_VARIANT_TYPE_BYTESTRING))
            {
                gsize size = 0;
                const auto* bytes = static_cast<const char*>(g_variant_get_fixed_array(ssid, &size, 1));
                // A name is any 32 bytes; shown only as valid UTF-8.
                std::string name(bytes, size);
                if (g_utf8_validate(name.data(), static_cast<gssize>(name.size()), nullptr))
                {
                    point.ssid = std::move(name);
                }
            }
            guchar strength = 0;
            g_variant_lookup(dict, "Strength", "y", &strength);
            point.strength = strength;
            point.frequency = static_cast<int>(U32(dict, "Frequency"));
            point.security = NmSecurity(U32(dict, "Flags"), U32(dict, "WpaFlags"), U32(dict, "RsnFlags"));
            point.active = path == active;
            point.iface = iface;
            return point;
        }
    }

    WifiScan ScanWifi(bool requestScan)
    {
        WifiScan scan;
        g_autoptr(GError) error = nullptr;
        g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
        if (bus == nullptr)
        {
            scan.problem = "The system bus cannot be reached.";
            return scan;
        }
        g_autoptr(GVariant) devices = Call(bus, ManagerPath, Service, "GetDevices", nullptr, "(ao)", &error);
        if (devices == nullptr)
        {
            scan.problem = "NetworkManager is not running, and Gibson asks it for the networks.";
            return scan;
        }
        std::vector<AccessPoint> points;
        bool adapter = false;
        for (const std::string& device : Paths(devices))
        {
            g_autoptr(GVariant) type = Property(bus, device.c_str(), DeviceInterface, "DeviceType");
            if (type == nullptr || !g_variant_is_of_type(type, G_VARIANT_TYPE_UINT32) || g_variant_get_uint32(type) != WifiDeviceType)
            {
                continue;
            }
            adapter = true;
            if (requestScan)
            {
                // Refused while one runs, or by policy: what it saw last will do.
                g_autoptr(GVariant) asked =
                    Call(bus, device.c_str(), WirelessInterface, "RequestScan", g_variant_new("(@a{sv})", g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
                        nullptr, nullptr);
            }
            std::string iface;
            if (g_autoptr(GVariant) name = Property(bus, device.c_str(), DeviceInterface, "Interface"))
            {
                if (g_variant_is_of_type(name, G_VARIANT_TYPE_STRING))
                {
                    iface = g_variant_get_string(name, nullptr);
                }
            }
            std::string active;
            if (g_autoptr(GVariant) current = Property(bus, device.c_str(), WirelessInterface, "ActiveAccessPoint"))
            {
                if (g_variant_is_of_type(current, G_VARIANT_TYPE_OBJECT_PATH))
                {
                    active = g_variant_get_string(current, nullptr);
                }
            }
            g_autoptr(GVariant) listed = Call(bus, device.c_str(), WirelessInterface, "GetAllAccessPoints", nullptr, "(ao)", nullptr);
            if (listed == nullptr)
            {
                continue;
            }
            for (const std::string& path : Paths(listed))
            {
                points.push_back(ReadPoint(bus, path, active, iface));
            }
        }
        if (!adapter)
        {
            scan.problem = "This computer has no Wi-Fi adapter.";
            return scan;
        }
        scan.networks = MergeAccessPoints(points, MaxWifiNetworks);
        return scan;
    }
}
