#include "World.h"

namespace Gibson
{
    World::World(std::string path, const ObjectKindRegistry& kinds)
        : m_kinds{kinds}
        , m_store{kinds}
        , m_file{std::move(path), kinds}
        , m_saves{[this] { SaveNow(); }}
    {
    }

    World::~World() = default;

    bool World::Load()
    {
        std::string data;
        return m_file.Read(data) && LoadFromData(data);
    }

    bool World::LoadFromData(const std::string& data)
    {
        std::vector<WorldObject> objects;
        if (!m_file.Parse(data, objects))
        {
            return false;
        }
        m_store.Replace(std::move(objects));
        Changed();
        return true;
    }

    void World::Save()
    {
        m_saves.Touch();
    }

    void World::SaveNow()
    {
        m_file.Write(ToData());
    }

    std::string World::ToData() const
    {
        return m_file.Serialize(m_store.Objects());
    }

    std::string World::Add(WorldObject object)
    {
        const std::string id = m_store.Add(std::move(object));
        Save();
        Changed();
        return id;
    }

    void World::Update(const WorldObject& object)
    {
        if (m_store.Update(object))
        {
            Save();
            Changed();
        }
    }

    void World::Remove(const std::string& id)
    {
        m_store.Remove(id);
        Save();
        Changed();
    }

    void World::Move(const std::string& id, float x, float z)
    {
        if (m_store.Move(id, x, z))
        {
            Save();
        }
    }
}
