#include "DeviceInventory.h"

#include "ExePath.h"
#include "Json.h"

#include <glib.h>

#include <algorithm>
#include <cctype>

namespace Gibson
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            for (char& c : out)
            {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }
    }

    std::optional<InventoryEntry> ParseInventoryEntry(const std::string& json)
    {
        const std::optional<JsonValue> root = JsonValue::Parse(json);
        if (!root || !root->IsObject())
        {
            return std::nullopt;
        }
        InventoryEntry entry;
        entry.mac = Lower((*root)["mac"].AsString());
        entry.address = (*root)["address"].AsString();
        if (entry.address.empty())
        {
            entry.address = (*root)["ip"].AsString();
        }
        if (entry.mac.empty() && entry.address.empty())
        {
            return std::nullopt;
        }
        entry.name = (*root)["name"].AsString();
        entry.vendor = (*root)["vendor"].AsString();
        entry.model = (*root)["model"].AsString();
        entry.notes = (*root)["notes"].AsString();
        return entry;
    }

    bool ApplyInventory(const std::vector<InventoryEntry>& entries, NetworkDevice& device)
    {
        const std::string mac = Lower(device.mac);
        const auto match = std::find_if(entries.begin(), entries.end(), [&](const InventoryEntry& e) {
            return (!e.mac.empty() && e.mac == mac) || (!e.address.empty() && e.address == device.address);
        });
        if (match == entries.end())
        {
            return false;
        }
        if (!match->name.empty())
        {
            device.name = match->name;
        }
        if (!match->vendor.empty())
        {
            device.vendor = match->vendor;
        }
        if (!match->model.empty())
        {
            device.model = match->model;
        }
        if (!match->notes.empty())
        {
            device.vendor += (device.vendor.empty() ? "" : " · ") + match->notes;
        }
        return true;
    }

    std::vector<InventoryEntry> LoadInventory(const std::vector<std::string>& folders)
    {
        std::vector<InventoryEntry> entries;
        for (const std::string& folder : folders)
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
                if (file.size() > 5 && file.compare(file.size() - 5, 5, ".json") == 0)
                {
                    names.push_back(file);
                }
            }
            std::sort(names.begin(), names.end());
            for (const std::string& name : names)
            {
                g_autofree char* path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                g_autofree char* text = nullptr;
                if (!g_file_get_contents(path, &text, nullptr, nullptr))
                {
                    continue;
                }
                if (std::optional<InventoryEntry> entry = ParseInventoryEntry(text))
                {
                    // A later folder (the user's) overrides the same target.
                    std::erase_if(entries, [&](const InventoryEntry& e) {
                        return (!entry->mac.empty() && e.mac == entry->mac) || (!entry->address.empty() && e.address == entry->address);
                    });
                    entries.push_back(std::move(*entry));
                }
            }
        }
        return entries;
    }

    std::vector<std::string> InventoryFolders()
    {
        std::vector<std::string> system;
        for (const char* const* dir = g_get_system_data_dirs(); *dir != nullptr; ++dir)
        {
            g_autofree char* path = g_build_filename(*dir, "gibson", "devices", nullptr);
            system.emplace_back(path);
        }
        std::vector<std::string> folders(system.rbegin(), system.rend());
        const std::string exe = ExecutablePath();
        if (!exe.empty())
        {
            g_autofree char* binDir = g_path_get_dirname(exe.c_str());
            for (const char* relative : {"../../data/devices", "../data/devices", "../share/gibson/devices"})
            {
                g_autofree char* joined = g_build_filename(binDir, relative, nullptr);
                g_autofree char* path = g_canonicalize_filename(joined, nullptr);
                if (std::find(folders.begin(), folders.end(), path) == folders.end())
                {
                    folders.emplace_back(path);
                }
            }
        }
        g_autofree char* user = g_build_filename(g_get_user_data_dir(), "gibson", "devices", nullptr);
        folders.emplace_back(user);
        g_autofree char* config = g_build_filename(g_get_user_config_dir(), "gibson", "devices", nullptr);
        folders.emplace_back(config);
        return folders;
    }
}
