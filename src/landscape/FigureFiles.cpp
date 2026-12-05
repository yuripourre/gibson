#include "FigureFiles.h"

#include "DataPaths.h"
#include "ExePath.h"
#include "GltfParser.h"
#include "ServiceCatalog.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <functional>

namespace Gibson
{
    namespace
    {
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

        bool NumberKey(const std::string& key)
        {
            return key == "sink" || key == "top" || key == "brim" || key == "brim-thickness" || key == "dome" || key == "height";
        }

        std::string Resolved(const std::string& path)
        {
            if (path.empty() || path[0] == '/')
            {
                return path;
            }
            if (path.rfind("~/", 0) == 0)
            {
                const std::string expanded = std::string(g_get_home_dir()) + path.substr(1);
                return !expanded.empty() && expanded[0] == '/' ? expanded : path;
            }
            if (const std::string found = ShareDataFile(path.c_str()); !found.empty())
            {
                return found;
            }
            return {};
        }

        std::vector<std::string> IconFolders()
        {
            std::vector<std::string> system;
            for (const char* const* dir = g_get_system_data_dirs(); *dir != nullptr; ++dir)
            {
                g_autofree char* path = g_build_filename(*dir, "gibson", "icons", nullptr);
                system.emplace_back(path);
            }
            std::vector<std::string> folders(system.rbegin(), system.rend());
            const std::string exe = ExecutablePath();
            if (!exe.empty())
            {
                g_autofree char* binDir = g_path_get_dirname(exe.c_str());
                for (const char* relative : {"../../data/icons", "../data/icons", "../share/gibson/icons"})
                {
                    g_autofree char* joined = g_build_filename(binDir, relative, nullptr);
                    g_autofree char* path = g_canonicalize_filename(joined, nullptr);
                    if (std::find(folders.begin(), folders.end(), path) == folders.end())
                    {
                        folders.emplace_back(path);
                    }
                }
            }
            g_autofree char* user = g_build_filename(g_get_user_data_dir(), "gibson", "icons", nullptr);
            folders.emplace_back(user);
            g_autofree char* config = g_build_filename(g_get_user_config_dir(), "gibson", "icons", nullptr);
            folders.emplace_back(config);
            return folders;
        }

        std::string ReadFile(const std::string& path)
        {
            g_autofree char* text = nullptr;
            gsize length = 0;
            if (!g_file_get_contents(path.c_str(), &text, &length, nullptr) || text == nullptr || length > MaxManifestBytes)
            {
                return {};
            }
            return std::string(text, length);
        }

        // Lines of key=value. # starts a comment. False when the file is not there.
        bool ParseLines(const std::string& text, const std::function<void(const std::string&, const std::string&)>& line)
        {
            if (text.empty())
            {
                return false;
            }
            size_t start = 0;
            while (start < text.size())
            {
                size_t end = text.find('\n', start);
                end = end == std::string::npos ? text.size() : end;
                const std::string row = Trimmed(text.substr(start, end - start));
                start = end + 1;
                const size_t equals = row.find('=');
                if (row.empty() || row[0] == '#' || equals == std::string::npos)
                {
                    continue;
                }
                line(Trimmed(row.substr(0, equals)), Trimmed(row.substr(equals + 1)));
            }
            return true;
        }
    }

    FigureSpec LoadFigureSpec(const std::string& relative)
    {
        FigureSpec spec;
        bool found = false;
        for (const std::string& folder : IconFolders())
        {
            g_autofree char* path = g_build_filename(folder.c_str(), relative.c_str(), nullptr);
            FigureSpec next;
            bool any = false;
            if (!ParseLines(ReadFile(path), [&](const std::string& key, const std::string& value) {
                    if (key == "id")
                    {
                        next.id = value;
                    }
                    else if (NumberKey(key))
                    {
                        char* last = nullptr;
                        const float number = std::strtof(value.c_str(), &last);
                        if (last != value.c_str() && last != nullptr && *last == '\0')
                        {
                            next.numbers[key] = number;
                            any = true;
                        }
                    }
                    else if (!value.empty())
                    {
                        next.files[key] = value;
                        any = true;
                    }
                }))
            {
                continue;
            }
            if (any)
            {
                spec = std::move(next);
                found = true;
            }
        }
        if (!found)
        {
            return {};
        }
        for (auto& [key, path] : spec.files)
        {
            path = Resolved(path);
        }
        return spec;
    }

    std::vector<HatRule> LoadHatRules()
    {
        std::vector<HatRule> rules;
        for (const std::string& folder : ServiceFolders())
        {
            g_autoptr(GDir) dir = g_dir_open(folder.c_str(), 0, nullptr);
            if (dir == nullptr)
            {
                continue;
            }
            std::vector<std::string> names;
            for (const char* name = g_dir_read_name(dir); name != nullptr; name = g_dir_read_name(dir))
            {
                const std::string file = name;
                if (file.size() > 4 && file.compare(file.size() - 4, 4, ".ini") == 0)
                {
                    names.push_back(file);
                }
            }
            std::sort(names.begin(), names.end());
            for (const std::string& name : names)
            {
                g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                HatRule rule;
                if (!ParseLines(ReadFile(path), [&](const std::string& key, const std::string& value) {
                        if (key == "id")
                        {
                            rule.id = value;
                        }
                        else if (key == "icon")
                        {
                            rule.icon = value;
                        }
                        else if (key == "units")
                        {
                            rule.units = Split(value);
                        }
                        else if (key == "prefix")
                        {
                            rule.prefix = value;
                        }
                    }))
                {
                    continue;
                }
                if (rule.id.empty() || rule.icon.empty() || (rule.units.empty() && rule.prefix.empty()))
                {
                    continue;
                }
                rule.icon = Resolved(rule.icon);
                const auto same = std::find_if(rules.begin(), rules.end(), [&](const HatRule& other) { return other.id == rule.id; });
                if (same != rules.end())
                {
                    *same = std::move(rule);
                }
                else
                {
                    rules.push_back(std::move(rule));
                }
            }
        }
        return rules;
    }

    std::shared_ptr<const ModelMesh> LoadFigureMesh(const std::string& path)
    {
        if (path.empty())
        {
            return {};
        }
        g_autofree char* data = nullptr;
        gsize length = 0;
        if (!g_file_get_contents(path.c_str(), &data, &length, nullptr) || data == nullptr || length == 0)
        {
            return {};
        }
        const auto parsed = ParseGltf({reinterpret_cast<const uint8_t*>(data), length}, path, {});
        if (!parsed || parsed->vertices.empty())
        {
            return {};
        }
        float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (const ModelVertex& vertex : parsed->vertices)
        {
            minX = std::min(minX, vertex.position[0]);
            maxX = std::max(maxX, vertex.position[0]);
            minY = std::min(minY, vertex.position[1]);
            maxY = std::max(maxY, vertex.position[1]);
            minZ = std::min(minZ, vertex.position[2]);
            maxZ = std::max(maxZ, vertex.position[2]);
        }
        auto mesh = std::make_shared<ModelMesh>(std::move(*parsed));
        mesh->size = {maxX - minX, maxY - std::min(minY, 0.0f), maxZ - minZ};
        mesh->colored = true;
        return mesh;
    }
}
