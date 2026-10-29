#include "Sensors.h"

#include "Text.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // The package sensor's input file, or empty when there is none.
        std::string FindPackageSensor()
        {
            g_autoptr(GDir) hwmon = g_dir_open("/sys/class/hwmon", 0, nullptr);
            const char* entry = nullptr;
            while (hwmon != nullptr && (entry = g_dir_read_name(hwmon)) != nullptr)
            {
                const std::string dir = std::string("/sys/class/hwmon/") + entry + "/";
                g_autoptr(GDir) files = g_dir_open(dir.c_str(), 0, nullptr);
                const char* file = nullptr;
                while (files != nullptr && (file = g_dir_read_name(files)) != nullptr)
                {
                    const std::string name = file;
                    if (!name.starts_with("temp") || !name.ends_with("_label"))
                    {
                        continue;
                    }
                    const std::vector<std::string> label = Lines(ReadText(dir + name));
                    if (!label.empty() && IsPackageLabel(label.front()))
                    {
                        return dir + name.substr(0, name.size() - 6) + "_input";
                    }
                }
            }
            return {};
        }
    }

    bool IsPackageLabel(std::string_view label)
    {
        return label.starts_with("Package id") || label == "Tctl" || label == "Tdie";
    }

    bool ShowLink(std::string_view name)
    {
        for (std::string_view hidden : {"lo", "veth", "docker", "br-", "virbr"})
        {
            if (name == hidden || (hidden != "lo" && name.starts_with(hidden)))
            {
                return false;
            }
        }
        return !name.empty();
    }

    Thermal ReadThermal()
    {
        static const std::string sensor = FindPackageSensor();
        Thermal thermal;
        if (!sensor.empty())
        {
            thermal.packageTemp = static_cast<double>(ToNumber(ReadText(sensor))) / 1000;
        }
        thermal.throttles = ToNumber(ReadText("/sys/devices/system/cpu/cpu0/thermal_throttle/package_throttle_count"));
        return thermal;
    }

    std::vector<SystemSample::LinkState> ReadLinks()
    {
        std::vector<SystemSample::LinkState> links;
        g_autoptr(GDir) net = g_dir_open("/sys/class/net", 0, nullptr);
        const char* entry = nullptr;
        while (net != nullptr && (entry = g_dir_read_name(net)) != nullptr)
        {
            if (!ShowLink(entry))
            {
                continue;
            }
            const std::string dir = std::string("/sys/class/net/") + entry + "/";
            const std::vector<std::string> state = Lines(ReadText(dir + "operstate"));
            const bool up = !state.empty() && (state.front() == "up" || state.front() == "unknown");
            // tun devices have no link layer (type 65534); WireGuard says so.
            const bool vpn = ReadText(dir + "uevent").find("DEVTYPE=wireguard") != std::string::npos ||
                ToNumber(ReadText(dir + "type")) == 65534;
            links.push_back({entry, up, vpn});
        }
        std::sort(links.begin(), links.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
        return links;
    }
}
