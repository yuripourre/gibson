#include "ServiceProbe.h"

#include <gio/gio.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>

namespace Gibson
{
    namespace
    {
        constexpr int BusTimeoutMs = 2000;
        // How long the manager's answers are kept: its scan of every unit file is the costly one.
        constexpr int64_t FilesEveryUs = 60 * G_USEC_PER_SEC;
        constexpr int64_t UnitsEveryUs = 5 * G_USEC_PER_SEC;
        constexpr const char* BusName = "org.freedesktop.systemd1";
        constexpr const char* BusPath = "/org/freedesktop/systemd1";
        constexpr const char* BusInterface = "org.freedesktop.systemd1.Manager";
        constexpr std::string_view ServiceSuffix = ".service";
        constexpr std::string_view EtcUnits = "/etc/systemd/system/";
        constexpr std::string_view LocalUnits = "/usr/local/lib/systemd/system/";
        constexpr std::string_view DockerUnit = "docker.service";

        std::string BaseName(const std::string& path)
        {
            const size_t slash = path.find_last_of('/');
            return slash == std::string::npos ? path : path.substr(slash + 1);
        }

        bool IsService(const std::string& name)
        {
            return name.size() > ServiceSuffix.size() && name.compare(name.size() - ServiceSuffix.size(), ServiceSuffix.size(), ServiceSuffix) == 0 &&
                g_utf8_validate(name.c_str(), -1, nullptr);
        }

        std::string ShortName(const std::string& unit)
        {
            return unit.substr(0, unit.size() - ServiceSuffix.size());
        }

        int Rank(const std::string& active)
        {
            if (active == "failed")
            {
                return 0;
            }
            if (active == "activating" || active == "deactivating")
            {
                return 1;
            }
            if (active == "active")
            {
                return 2;
            }
            return 3;
        }

        std::string KeptDescription(const std::string& text)
        {
            return g_utf8_validate(text.c_str(), -1, nullptr) ? text : std::string();
        }

        // A unit you added, one you turned on, or Docker when its unit file is installed.
        bool IsOurs(const std::string& path, const std::string& unit, const std::string& state)
        {
            const bool added = path.starts_with(EtcUnits) || path.starts_with(LocalUnits);
            const bool turnedOn = state == "enabled" || state == "enabled-runtime";
            return added || turnedOn || unit == DockerUnit;
        }
    }

    struct ServiceProbe::Bus
    {
        GDBusConnection* connection{};
    };

    ServiceProbe::ServiceProbe() = default;

    ServiceProbe::~ServiceProbe()
    {
        if (m_bus != nullptr)
        {
            if (m_bus->connection != nullptr)
            {
                g_object_unref(m_bus->connection);
            }
            delete m_bus;
        }
    }

    std::vector<SystemService> MergeServices(const std::vector<UnitFileRecord>& files, const std::vector<LoadedUnitRecord>& loaded)
    {
        std::map<std::string, LoadedUnitRecord> byName;
        for (const LoadedUnitRecord& unit : loaded)
        {
            const std::string name = BaseName(unit.name);
            if (IsService(name))
            {
                byName.emplace(name, unit);
            }
        }
        std::map<std::string, SystemService> services;
        for (const UnitFileRecord& file : files)
        {
            const std::string unit = BaseName(file.name);
            if (!IsService(unit) || !IsOurs(file.name, unit, file.state) || services.count(unit))
            {
                continue;
            }
            SystemService service;
            service.name = ShortName(unit);
            service.fileState = file.state;
            service.active = "inactive";
            service.sub = "dead";
            if (const auto found = byName.find(unit); found != byName.end())
            {
                service.description = KeptDescription(found->second.description);
                service.active = found->second.active.empty() ? service.active : found->second.active;
                service.sub = found->second.sub.empty() ? service.sub : found->second.sub;
                byName.erase(found);
            }
            services.emplace(unit, std::move(service));
        }
        std::vector<SystemService> out;
        out.reserve(services.size());
        for (auto& [unit, service] : services)
        {
            (void)unit;
            out.push_back(std::move(service));
        }
        std::sort(out.begin(), out.end(), [](const SystemService& a, const SystemService& b) {
            const int rank = Rank(a.active) - Rank(b.active);
            return rank != 0 ? rank < 0 : a.name < b.name;
        });
        return out;
    }

    namespace
    {
        std::optional<GVariant*> Call(GDBusConnection* connection, const char* method, const GVariantType* replyType)
        {
            g_autoptr(GError) error = nullptr;
            GVariant* reply = g_dbus_connection_call_sync(connection, BusName, BusPath, BusInterface, method, nullptr, replyType,
                G_DBUS_CALL_FLAGS_NO_AUTO_START, BusTimeoutMs, nullptr, &error);
            if (reply == nullptr)
            {
                return std::nullopt;
            }
            return reply;
        }

        std::string Field(GVariant* child, int index)
        {
            g_autoptr(GVariant) value = g_variant_get_child_value(child, static_cast<gsize>(index));
            const char* text = g_variant_get_string(value, nullptr);
            return text != nullptr ? text : std::string();
        }

        std::optional<std::vector<UnitFileRecord>> ReadFiles(GDBusConnection* connection)
        {
            const auto reply = Call(connection, "ListUnitFiles", G_VARIANT_TYPE("(a(ss))"));
            if (!reply)
            {
                return std::nullopt;
            }
            g_autoptr(GVariant) held = *reply;
            g_autoptr(GVariant) list = g_variant_get_child_value(held, 0);
            std::vector<UnitFileRecord> files;
            GVariantIter iter;
            g_variant_iter_init(&iter, list);
            while (GVariant* child = g_variant_iter_next_value(&iter))
            {
                files.push_back({Field(child, 0), Field(child, 1)});
                g_variant_unref(child);
            }
            return files;
        }

        std::optional<std::vector<LoadedUnitRecord>> ReadUnits(GDBusConnection* connection)
        {
            const auto reply = Call(connection, "ListUnits", G_VARIANT_TYPE("(a(ssssssouso))"));
            if (!reply)
            {
                return std::nullopt;
            }
            g_autoptr(GVariant) held = *reply;
            g_autoptr(GVariant) list = g_variant_get_child_value(held, 0);
            std::vector<LoadedUnitRecord> units;
            GVariantIter iter;
            g_variant_iter_init(&iter, list);
            while (GVariant* child = g_variant_iter_next_value(&iter))
            {
                // name, description, load, active, sub, then the job, which we do not keep.
                units.push_back({Field(child, 0), Field(child, 1), Field(child, 3), Field(child, 4)});
                g_variant_unref(child);
            }
            return units;
        }
    }

#ifndef _WIN32
    void ServiceProbe::Read(SystemSample& sample)
    {
        if (m_bus == nullptr)
        {
            m_bus = new Bus();
        }
        if (m_bus->connection == nullptr)
        {
            m_bus->connection = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
        }
        if (m_bus->connection == nullptr)
        {
            sample.services.clear();
            m_last.clear();
            return;
        }
        const int64_t now = g_get_monotonic_time();
        const bool askFiles = m_filesAt == 0 || now - m_filesAt >= FilesEveryUs;
        const bool askUnits = m_unitsAt == 0 || now - m_unitsAt >= UnitsEveryUs;
        if (!askFiles && !askUnits)
        {
            sample.services = m_last;
            return;
        }
        std::optional<std::vector<UnitFileRecord>> files;
        std::optional<std::vector<LoadedUnitRecord>> units;
        if (askFiles)
        {
            files = ReadFiles(m_bus->connection);
        }
        if (askUnits)
        {
            units = ReadUnits(m_bus->connection);
        }
        if ((askFiles && askUnits && !files && !units) || (askFiles != askUnits && !files && !units))
        {
            g_object_unref(m_bus->connection);
            m_bus->connection = nullptr;
            m_filesAt = m_unitsAt = 0;
            sample.services = m_last;
            return;
        }
        if (files)
        {
            m_files = std::move(*files);
            m_filesAt = now;
        }
        if (units)
        {
            m_units = std::move(*units);
            m_unitsAt = now;
        }
        m_last = MergeServices(m_files, m_units);
        sample.services = m_last;
    }
#endif
}
