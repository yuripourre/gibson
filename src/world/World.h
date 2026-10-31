#pragma once

#include "SaveDebounce.h"
#include "WorldFile.h"
#include "WorldObject.h"
#include "WorldPlacement.h"
#include "WorldStore.h"
#include "kinds/ObjectKindRegistry.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    // The hand-built world: placed objects, kept in ~/.config/gibson/world.ini
    // as one "[object <id>]" group each. Saves are debounced.
    //
    // This is the facade; the objects live in a WorldStore, the file is a
    // WorldFile, free spots come from WorldPlacement, and what each kind of
    // object is comes from the ObjectKindRegistry.
    class World
    {
    public:
        explicit World(std::string path, const ObjectKindRegistry& kinds = BuiltinKinds());
        ~World();

        // False when there is no saved world yet (first run).
        bool Load();
        void Save();
        void SaveNow();
        // The world.ini text: what Load reads and SaveNow writes.
        bool LoadFromData(const std::string& data);
        std::string ToData() const;

        const ObjectKindRegistry& Kinds() const { return m_kinds; }
        const std::vector<WorldObject>& Objects() const { return m_store.Objects(); }
        const WorldObject* Find(const std::string& id) const { return m_store.Find(id); }
        // The object pointing at `target` (paths and urls), if any.
        const WorldObject* FindTarget(const std::string& target) const { return m_store.FindTarget(target); }

        // Runs after objects are added, changed, removed or loaded (not moved).
        void SetChanged(std::function<void()> changed) { m_changed = std::move(changed); }

        // Assigns an id and returns it.
        std::string Add(WorldObject object);
        void Update(const WorldObject& object);
        void Remove(const std::string& id);
        void Move(const std::string& id, float x, float z);

        // The free spot nearest (x, z), searching outward on a ring of cells.
        std::pair<float, float> FreeSpot(float x, float z) const { return Placement().FreeSpot(x, z); }
        // Where new things go when no point was given: in front of everything.
        std::pair<float, float> Frontier() const { return Placement().Frontier(); }
        // Like FreeSpot, but never inside the folder pad rectangle.
        std::pair<float, float> FreeSpotOutside(float x, float z, float padMinX, float padMaxX, float padMinZ, float padMaxZ) const
        {
            return Placement().FreeSpotOutside(x, z, padMinX, padMaxX, padMinZ, padMaxZ);
        }

    private:
        WorldPlacement Placement() const { return WorldPlacement(m_store.Objects()); }

        const ObjectKindRegistry& m_kinds;
        WorldStore m_store;
        WorldFile m_file;
        SaveDebounce m_saves;
        std::function<void()> m_changed;

        void Changed()
        {
            if (m_changed)
            {
                m_changed();
            }
        }
    };
}
