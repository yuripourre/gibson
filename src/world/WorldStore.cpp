#include "WorldStore.h"

#include <algorithm>
#include <cstdlib>

namespace Gibson
{
    const WorldObject* WorldStore::Find(const std::string& id) const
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

    const WorldObject* WorldStore::FindTarget(const std::string& target) const
    {
        for (const WorldObject& object : m_objects)
        {
            if (m_kinds.Of(object).HasTarget() && object.target == target)
            {
                return &object;
            }
        }
        return nullptr;
    }

    void WorldStore::Replace(std::vector<WorldObject> objects)
    {
        m_objects = std::move(objects);
        for (const WorldObject& object : m_objects)
        {
            m_nextId = std::max(m_nextId, std::atoi(object.id.c_str()) + 1);
        }
    }

    std::string WorldStore::Add(WorldObject object)
    {
        object.id = std::to_string(m_nextId++);
        const std::string id = object.id;
        m_objects.push_back(std::move(object));
        return id;
    }

    bool WorldStore::Update(const WorldObject& object)
    {
        for (WorldObject& existing : m_objects)
        {
            if (existing.id == object.id)
            {
                existing = object;
                return true;
            }
        }
        return false;
    }

    void WorldStore::Remove(const std::string& id)
    {
        std::erase_if(m_objects, [&](const WorldObject& object) { return object.id == id; });
    }

    bool WorldStore::Move(const std::string& id, float x, float z)
    {
        for (WorldObject& object : m_objects)
        {
            if (object.id == id)
            {
                object.x = x;
                object.z = z;
                return true;
            }
        }
        return false;
    }
}
