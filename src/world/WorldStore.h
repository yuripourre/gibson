#pragma once

// The placed objects in memory: adding, changing, removing and finding them.
// Knows nothing of files or free spots.

#include "WorldObject.h"
#include "kinds/ObjectKindRegistry.h"

#include <string>
#include <vector>

namespace Gibson
{
    class WorldStore
    {
    public:
        explicit WorldStore(const ObjectKindRegistry& kinds)
            : m_kinds{kinds}
        {
        }

        const std::vector<WorldObject>& Objects() const { return m_objects; }
        const WorldObject* Find(const std::string& id) const;
        // The object pointing at `target` (paths and urls), if any.
        const WorldObject* FindTarget(const std::string& target) const;

        // Takes these as all the objects; new ids continue after the highest.
        void Replace(std::vector<WorldObject> objects);
        // Assigns an id and returns it.
        std::string Add(WorldObject object);
        // False when no object has this id.
        bool Update(const WorldObject& object);
        void Remove(const std::string& id);
        bool Move(const std::string& id, float x, float z);

    private:
        const ObjectKindRegistry& m_kinds;
        std::vector<WorldObject> m_objects;
        int m_nextId{1};
    };
}
