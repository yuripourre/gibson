#include "World.h"

#include "math.h"

#include <glib/gstdio.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr guint SaveDelayMs = 400;
        // Objects closer than this (center to center) overlap.
        constexpr float Spacing = 2.3f;
        constexpr const char* GroupPrefix = "object ";

        const char* TypeName(ObjectType type)
        {
            switch (type)
            {
                case ObjectType::Url:
                    return "url";
                case ObjectType::Command:
                    return "command";
                case ObjectType::Unassigned:
                    return "unassigned";
                default:
                    return "path";
            }
        }

        ObjectType TypeFrom(const char* name)
        {
            if (g_strcmp0(name, "url") == 0)
            {
                return ObjectType::Url;
            }
            if (g_strcmp0(name, "command") == 0)
            {
                return ObjectType::Command;
            }
            if (g_strcmp0(name, "unassigned") == 0)
            {
                return ObjectType::Unassigned;
            }
            return ObjectType::Path;
        }

        std::string ReadString(GKeyFile* file, const char* group, const char* key)
        {
            g_autofree char* value = g_key_file_get_string(file, group, key, nullptr);
            return value ? value : "";
        }

        float ReadFloat(GKeyFile* file, const char* group, const char* key)
        {
            const double value = g_key_file_get_double(file, group, key, nullptr);
            return std::isfinite(value) ? static_cast<float>(value) : 0;
        }
    }

    World::World(std::string path)
        : m_path{std::move(path)}
    {
    }

    World::~World()
    {
        if (m_saveTimer)
        {
            g_source_remove(m_saveTimer);
            m_saveTimer = 0;
            SaveNow();
        }
    }

    bool World::Load()
    {
        g_autofree char* data = nullptr;
        gsize length = 0;
        if (!g_file_get_contents(m_path.c_str(), &data, &length, nullptr))
        {
            return false;
        }
        return LoadFromData(std::string(data, length));
    }

    bool World::LoadFromData(const std::string& data)
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (!g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            return false;
        }
        m_objects.clear();
        gsize count = 0;
        g_auto(GStrv) groups = g_key_file_get_groups(file, &count);
        for (gsize i = 0; i < count; ++i)
        {
            const char* group = groups[i];
            if (!g_str_has_prefix(group, GroupPrefix))
            {
                continue;
            }
            WorldObject object;
            object.id = group + std::char_traits<char>::length(GroupPrefix);
            object.type = TypeFrom(ReadString(file, group, "type").c_str());
            object.name = ReadString(file, group, "name");
            object.target = ReadString(file, group, "target");
            object.command = ReadString(file, group, "command");
            object.cwd = ReadString(file, group, "cwd");
            object.model = ReadString(file, group, "model");
            object.x = ReadFloat(file, group, "x");
            object.z = ReadFloat(file, group, "z");
            m_nextId = std::max(m_nextId, std::atoi(object.id.c_str()) + 1);
            m_objects.push_back(std::move(object));
        }
        return true;
    }

    void World::Save()
    {
        if (m_saveTimer)
        {
            g_source_remove(m_saveTimer);
        }
        m_saveTimer = g_timeout_add(SaveDelayMs, &World::OnSave, this);
    }

    gboolean World::OnSave(gpointer data)
    {
        auto* self = static_cast<World*>(data);
        self->m_saveTimer = 0;
        self->SaveNow();
        return G_SOURCE_REMOVE;
    }

    void World::SaveNow()
    {
        const std::string data = ToData();
        g_autofree char* directory = g_path_get_dirname(m_path.c_str());
        g_mkdir_with_parents(directory, 0700);
        g_autoptr(GError) error = nullptr;
        if (!g_file_set_contents(m_path.c_str(), data.c_str(), static_cast<gssize>(data.size()), &error))
        {
            std::cerr << "cannot save " << m_path << ": " << error->message << std::endl;
        }
    }

    std::string World::ToData() const
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        for (const WorldObject& object : m_objects)
        {
            const std::string group = GroupPrefix + object.id;
            const char* g = group.c_str();
            g_key_file_set_string(file, g, "type", TypeName(object.type));
            if (!object.name.empty())
            {
                g_key_file_set_string(file, g, "name", object.name.c_str());
            }
            if (!object.target.empty())
            {
                g_key_file_set_string(file, g, "target", object.target.c_str());
            }
            if (object.type == ObjectType::Command)
            {
                g_key_file_set_string(file, g, "command", object.command.c_str());
                if (!object.cwd.empty())
                {
                    g_key_file_set_string(file, g, "cwd", object.cwd.c_str());
                }
            }
            if (!object.model.empty())
            {
                g_key_file_set_string(file, g, "model", object.model.c_str());
            }
            // Two decimals are plenty, and keep the file readable.
            char number[G_ASCII_DTOSTR_BUF_SIZE];
            g_key_file_set_value(file, g, "x", g_ascii_formatd(number, sizeof(number), "%.2f", object.x));
            g_key_file_set_value(file, g, "z", g_ascii_formatd(number, sizeof(number), "%.2f", object.z));
        }
        gsize length = 0;
        g_autofree char* data = g_key_file_to_data(file, &length, nullptr);
        return data ? std::string(data, length) : std::string{};
    }

    const WorldObject* World::Find(const std::string& id) const
    {
        for (const WorldObject& object : m_objects)
        {
            if (object.id == id)
            {
                return &object;
            }
        }
        return nullptr;
    }

    const WorldObject* World::FindTarget(const std::string& target) const
    {
        for (const WorldObject& object : m_objects)
        {
            if (object.type != ObjectType::Command && object.type != ObjectType::Unassigned && object.target == target)
            {
                return &object;
            }
        }
        return nullptr;
    }

    std::string World::Add(WorldObject object)
    {
        object.id = std::to_string(m_nextId++);
        const std::string id = object.id;
        m_objects.push_back(std::move(object));
        Save();
        return id;
    }

    void World::Update(const WorldObject& object)
    {
        for (WorldObject& existing : m_objects)
        {
            if (existing.id == object.id)
            {
                existing = object;
                Save();
                return;
            }
        }
    }

    void World::Remove(const std::string& id)
    {
        std::erase_if(m_objects, [&](const WorldObject& object) { return object.id == id; });
        Save();
    }

    void World::Move(const std::string& id, float x, float z)
    {
        for (WorldObject& object : m_objects)
        {
            if (object.id == id)
            {
                object.x = x;
                object.z = z;
                Save();
                return;
            }
        }
    }

    std::pair<float, float> World::FreeSpot(float x, float z) const
    {
        auto free = [&](float px, float pz) {
            for (const WorldObject& object : m_objects)
            {
                if (std::hypot(object.x - px, object.z - pz) < Spacing)
                {
                    return false;
                }
            }
            return true;
        };
        if (free(x, z))
        {
            return {x, z};
        }
        // Rings of candidates, nearest first.
        for (int ring = 1; ring < 40; ++ring)
        {
            const float radius = ring * Spacing * 0.75f;
            const int steps = 6 * ring;
            for (int step = 0; step < steps; ++step)
            {
                const float angle = 2 * Pi * step / steps;
                const float px = x + std::cos(angle) * radius;
                const float pz = z + std::sin(angle) * radius;
                if (free(px, pz))
                {
                    return {px, pz};
                }
            }
        }
        return {x, z};
    }

    std::pair<float, float> World::Frontier() const
    {
        if (m_objects.empty())
        {
            return {0, 0};
        }
        float sumX = 0;
        float maxZ = -1e30f;
        for (const WorldObject& object : m_objects)
        {
            sumX += object.x;
            maxZ = std::max(maxZ, object.z);
        }
        return FreeSpot(sumX / m_objects.size(), maxZ + Spacing);
    }

    std::pair<float, float> World::FreeSpotOutside(float x, float z, float padMinX, float padMaxX, float padMinZ, float padMaxZ) const
    {
        auto outside = [&](float px, float pz) {
            return px < padMinX || px > padMaxX || pz < padMinZ || pz > padMaxZ;
        };
        if (outside(x, z))
        {
            const auto spot = FreeSpot(x, z);
            if (outside(spot.first, spot.second))
            {
                return spot;
            }
        }
        for (int ring = 1; ring < 80; ++ring)
        {
            const float radius = ring * Spacing * 0.75f;
            const int steps = 6 * ring;
            for (int step = 0; step < steps; ++step)
            {
                const float angle = 2 * Pi * step / steps;
                const float px = x + std::cos(angle) * radius;
                const float pz = z + std::sin(angle) * radius;
                if (!outside(px, pz))
                {
                    continue;
                }
                const auto spot = FreeSpot(px, pz);
                if (outside(spot.first, spot.second))
                {
                    return spot;
                }
            }
        }
        return FreeSpot(x, z);
    }
}
