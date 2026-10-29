#include "WorldEntries.h"

#include "Uris.h"

#include <gio/gio.h>

#include <algorithm>
#include <cmath>

namespace Gibson
{
    std::string CommandUri(const std::string& id)
    {
        return CommandScheme + id;
    }

    float SnapToGrid(float coordinate)
    {
        constexpr float GridStep = 0.25f;
        return std::round(coordinate / GridStep) * GridStep;
    }

    std::string ObjectUri(const WorldObject& object)
    {
        return object.type == ObjectType::Command ? CommandUri(object.id) : object.target;
    }

    std::vector<std::string> PathTargets(const std::vector<WorldObject>& objects)
    {
        std::vector<std::string> uris;
        for (const WorldObject& object : objects)
        {
            if (object.type == ObjectType::Path)
            {
                uris.push_back(object.target);
            }
        }
        return uris;
    }

    WorldEntries EntriesForObjects(const std::vector<WorldObject>& objects, std::vector<Entry> stats, const FormatRegistry& formats)
    {
        WorldEntries world;
        size_t next = 0;
        for (const WorldObject& object : objects)
        {
            Entry entry;
            switch (object.type)
            {
                case ObjectType::Path:
                    if (next < stats.size())
                    {
                        entry = std::move(stats[next]);
                    }
                    ++next;
                    break;
                case ObjectType::Url:
                    entry.name = HostOf(object.target);
                    entry.format = formats.ByName(FormatNames::Link);
                    break;
                case ObjectType::Command:
                    entry.format = formats.ByName(FormatNames::Command);
                    break;
            }
            entry.uri = ObjectUri(object);
            entry.id = object.id;
            if (!object.name.empty())
            {
                entry.name = object.name;
            }
            world.entries.push_back(std::move(entry));
            world.positions.emplace_back(object.x, object.z);
        }
        return world;
    }

    void AddGateway(WorldEntries& world, const std::string& uri, const std::string& name, const FormatRegistry& formats)
    {
        // A folder placed in the world is already its own way in.
        if (std::any_of(world.entries.begin(), world.entries.end(), [&](const Entry& entry) { return entry.uri == uri; }))
        {
            return;
        }
        // One grid cell in front of the front row, at its left end.
        constexpr float Gap = 2.2f;
        float x = 0, z = 0;
        if (!world.positions.empty())
        {
            x = 1e30f;
            z = -1e30f;
            for (const auto& [px, pz] : world.positions)
            {
                x = std::min(x, px);
                z = std::max(z, pz);
            }
            z += Gap;
        }
        Entry door;
        door.name = "↑ " + name;
        door.uri = uri;
        door.format = formats.ByName(FormatNames::Gateway);
        world.entries.insert(world.entries.begin(), std::move(door));
        world.positions.insert(world.positions.begin(), {SnapToGrid(x), SnapToGrid(z)});
    }

    std::optional<WorldObject> ParseWorldSpec(const std::string& spec)
    {
        g_auto(GStrv) parts = g_strsplit(spec.c_str(), "|", 4);
        const guint count = g_strv_length(parts);
        WorldObject object;
        if (count >= 3 && g_str_equal(parts[0], "url"))
        {
            object.type = ObjectType::Url;
            object.name = parts[1];
            object.target = NormalizeUrl(parts[2]);
        }
        else if (count >= 3 && g_str_equal(parts[0], "command"))
        {
            object.type = ObjectType::Command;
            object.name = parts[1];
            object.command = parts[2];
            object.cwd = count >= 4 ? parts[3] : "";
        }
        else if (count >= 2 && g_str_equal(parts[0], "path"))
        {
            object.target = parts[1];
        }
        else
        {
            return std::nullopt;
        }
        return object;
    }

    std::vector<WorldObject> ObjectsForDrop(const std::vector<std::string>& items)
    {
        std::vector<WorldObject> objects;
        for (const std::string& item : items)
        {
            WorldObject object;
            if (g_str_has_prefix(item.c_str(), "file://"))
            {
                object.target = item;
            }
            else if (g_path_is_absolute(item.c_str()))
            {
                g_autoptr(GFile) file = g_file_new_for_path(item.c_str());
                g_autofree char* uri = g_file_get_uri(file);
                object.target = uri;
            }
            else if (item.find("://") != std::string::npos)
            {
                object.type = ObjectType::Url;
                object.target = item;
            }
            else
            {
                continue;
            }
            objects.push_back(std::move(object));
        }
        return objects;
    }
}
