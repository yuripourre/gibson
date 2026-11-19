#include "ServiceCatalog.h"

#include "DataPaths.h"
#include "ExePath.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>

namespace Gibson
{
    namespace
    {
        constexpr int MaxPort = 65535;
        constexpr size_t MaxServices = 64;
        constexpr size_t MaxManifestBytes = 16 * 1024;

        std::string Trimmed(const std::string& text)
        {
            const size_t first = text.find_first_not_of(" \t\r");
            if (first == std::string::npos)
            {
                return {};
            }
            return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
        }

        std::vector<std::string> Split(const std::string& text)
        {
            std::vector<std::string> parts;
            size_t start = 0;
            while (start <= text.size())
            {
                size_t end = text.find(',', start);
                end = end == std::string::npos ? text.size() : end;
                if (std::string part = Trimmed(text.substr(start, end - start)); !part.empty())
                {
                    parts.push_back(std::move(part));
                }
                start = end + 1;
            }
            return parts;
        }

        std::string Expanded(const std::string& path)
        {
            if (path.rfind("~/", 0) == 0)
            {
                return std::string(g_get_home_dir()) + path.substr(1);
            }
            return path;
        }
    }

    std::optional<ServiceSpec> ParseServiceSpec(const std::string& text)
    {
        if (text.size() > MaxManifestBytes)
        {
            return std::nullopt;
        }
        ServiceSpec spec;
        size_t start = 0;
        while (start < text.size())
        {
            size_t end = text.find('\n', start);
            end = end == std::string::npos ? text.size() : end;
            const std::string line = Trimmed(text.substr(start, end - start));
            start = end + 1;
            const size_t equals = line.find('=');
            if (line.empty() || line[0] == '#' || equals == std::string::npos)
            {
                continue;
            }
            const std::string key = Trimmed(line.substr(0, equals));
            const std::string value = Trimmed(line.substr(equals + 1));
            if (key == "id")
            {
                spec.id = value;
            }
            else if (key == "label")
            {
                spec.label = value;
            }
            else if (key == "icon")
            {
                spec.icon = value;
            }
            else if (key == "model")
            {
                spec.model = value;
            }
            else if (key == "processes")
            {
                spec.processes = Split(value);
            }
            else if (key == "users")
            {
                spec.users = Split(value);
            }
            else if (key == "binaries")
            {
                spec.binaries = Split(value);
            }
            else if (key == "ports")
            {
                for (const std::string& part : Split(value))
                {
                    char* last = nullptr;
                    const long port = std::strtol(part.c_str(), &last, 10);
                    if (last != part.c_str() && *last == '\0' && port > 0 && port <= MaxPort)
                    {
                        spec.ports.push_back(static_cast<int>(port));
                    }
                }
            }
        }
        if (spec.id.empty() || (spec.ports.empty() && spec.processes.empty() && spec.users.empty()) || !g_utf8_validate(spec.id.c_str(), -1, nullptr) ||
            !g_utf8_validate(spec.label.c_str(), -1, nullptr))
        {
            return std::nullopt;
        }
        if (spec.label.empty())
        {
            spec.label = spec.id;
        }
        return spec;
    }

    void ServiceCatalog::Add(ServiceSpec spec)
    {
        auto same = std::find_if(m_specs.begin(), m_specs.end(), [&](const ServiceSpec& other) { return other.id == spec.id; });
        if (same != m_specs.end())
        {
            *same = std::move(spec);
        }
        else if (m_specs.size() < MaxServices)
        {
            m_specs.push_back(std::move(spec));
        }
        Reindex();
    }

    void ServiceCatalog::Reindex()
    {
        m_byPort.clear();
        for (size_t i = 0; i < m_specs.size(); ++i)
        {
            for (int port : m_specs[i].ports)
            {
                m_byPort.emplace_back(port, i);
            }
        }
        // Stable, so the earlier of two services claiming a port keeps it.
        std::stable_sort(m_byPort.begin(), m_byPort.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    }

    const ServiceSpec* ServiceCatalog::ForPort(int port) const
    {
        const auto found = std::lower_bound(m_byPort.begin(), m_byPort.end(), port, [](const auto& entry, int wanted) { return entry.first < wanted; });
        return found != m_byPort.end() && found->first == port ? &m_specs[found->second] : nullptr;
    }

    const ServiceSpec* ServiceCatalog::ForProcess(const std::string& process) const
    {
        if (process.empty())
        {
            return nullptr;
        }
        const auto found = std::find_if(m_specs.begin(), m_specs.end(), [&](const ServiceSpec& spec) {
            return std::any_of(spec.processes.begin(), spec.processes.end(),
                [&](const std::string& pattern) { return g_pattern_match_simple(pattern.c_str(), process.c_str()) != FALSE; });
        });
        return found != m_specs.end() ? &*found : nullptr;
    }

    const ServiceSpec* ServiceCatalog::ForUser(const std::string& user) const
    {
        if (user.empty())
        {
            return nullptr;
        }
        const auto found = std::find_if(m_specs.begin(), m_specs.end(),
            [&](const ServiceSpec& spec) { return std::find(spec.users.begin(), spec.users.end(), user) != spec.users.end(); });
        return found != m_specs.end() ? &*found : nullptr;
    }

    const ServiceSpec* ServiceCatalog::ForId(const std::string& id) const
    {
        const auto found = std::find_if(m_specs.begin(), m_specs.end(), [&](const ServiceSpec& spec) { return spec.id == id; });
        return found != m_specs.end() ? &*found : nullptr;
    }

    std::vector<int> ServiceCatalog::InstalledPorts(const HostFiles& files) const
    {
        std::vector<int> ports;
        for (const ServiceSpec& spec : m_specs)
        {
            if (!spec.ports.empty() && std::any_of(spec.binaries.begin(), spec.binaries.end(), [&](const std::string& path) { return files.Exists(Expanded(path)); }))
            {
                ports.push_back(spec.ports.front());
            }
        }
        std::sort(ports.begin(), ports.end());
        return ports;
    }

    std::string ServiceIconId(const ServiceSpec& spec)
    {
        return "gibson-service-" + spec.id;
    }

    ServiceCatalog LoadServiceCatalog(const std::vector<std::string>& folders, const HostFiles& files)
    {
        ServiceCatalog catalog;
        for (const std::string& folder : folders)
        {
            std::vector<std::string> names = files.List(folder);
            std::sort(names.begin(), names.end());
            for (const std::string& name : names)
            {
                if (name.size() < 5 || name.compare(name.size() - 4, 4, ".ini") != 0)
                {
                    continue;
                }
                const std::string text = files.Read(folder + "/" + name);
                std::optional<ServiceSpec> spec = ParseServiceSpec(text);
                if (!spec)
                {
                    continue;
                }
                for (std::string* file : {&spec->icon, &spec->model})
                {
                    if (!file->empty() && (*file)[0] != '/')
                    {
                        *file = ShareDataFile(file->c_str());
                    }
                }
                catalog.Add(std::move(*spec));
            }
        }
        return catalog;
    }

    std::vector<std::string> ServiceFolders()
    {
        std::vector<std::string> folders;
        const char* const* dirs = g_get_system_data_dirs();
        // System dirs come in order of preference; load the least preferred first.
        std::vector<std::string> system;
        for (; *dirs != nullptr; ++dirs)
        {
            g_autofree char* path = g_build_filename(*dirs, "gibson", "services", nullptr);
            system.push_back(path);
        }
        folders.assign(system.rbegin(), system.rend());
        // Beside the program: an install under a prefix, or the source tree itself.
        const std::string exe = ExecutablePath();
        if (!exe.empty())
        {
            g_autofree char* binDir = g_path_get_dirname(exe.c_str());
            // Least preferred first. ../data is the source tree when the program
            // lives in build/; ../share is an install beside the program.
            for (const char* relative : {"../../data/services", "../data/services", "../share/gibson/services"})
            {
                g_autofree char* joined = g_build_filename(binDir, relative, nullptr);
                g_autofree char* path = g_canonicalize_filename(joined, nullptr);
                if (std::find(folders.begin(), folders.end(), path) == folders.end())
                {
                    folders.push_back(path);
                }
            }
        }
        g_autofree char* user = g_build_filename(g_get_user_data_dir(), "gibson", "services", nullptr);
        folders.push_back(user);
        g_autofree char* config = g_build_filename(g_get_user_config_dir(), "gibson", "services", nullptr);
        folders.push_back(config);
        return folders;
    }
}
