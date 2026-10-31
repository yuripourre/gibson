#pragma once

#include <glib.h>

#include <string>
#include <utility>
#include <vector>

namespace Gibson
{
    enum class ObjectType
    {
        // A file, folder or symlink anywhere on disk (a shortcut, not a copy).
        Path,
        // A web address.
        Url,
        // A shell command line, run in a terminal.
        Command,
        // A 3D model icon with nothing assigned yet.
        Unassigned,
    };

    struct WorldObject
    {
        std::string id;
        ObjectType type{ObjectType::Path};
        // Label; empty for paths, which show the file's own name.
        std::string name;
        // File uri for paths, the address for urls.
        std::string target;
        // Commands only.
        std::string command;
        std::string cwd;
        // Cache key for a custom 3D look (see ModelStore).
        std::string model;
        float x{};
        float z{};
    };

    // The hand-built world: placed objects, kept in ~/.config/gibson/world.ini
    // as one "[object <id>]" group each. Saves are debounced.
    class World
    {
    public:
        explicit World(std::string path);
        ~World();

        // False when there is no saved world yet (first run).
        bool Load();
        void Save();
        void SaveNow();
        // The world.ini text: what Load reads and SaveNow writes.
        bool LoadFromData(const std::string& data);
        std::string ToData() const;

        const std::vector<WorldObject>& Objects() const { return m_objects; }
        const WorldObject* Find(const std::string& id) const;
        // The object pointing at `target` (paths and urls), if any.
        const WorldObject* FindTarget(const std::string& target) const;

        // Assigns an id and returns it.
        std::string Add(WorldObject object);
        void Update(const WorldObject& object);
        void Remove(const std::string& id);
        void Move(const std::string& id, float x, float z);

        // The free spot nearest (x, z), searching outward on a ring of cells.
        std::pair<float, float> FreeSpot(float x, float z) const;

        // Where new things go when no point was given: in front of everything.
        std::pair<float, float> Frontier() const;

        // Like FreeSpot, but never inside the folder pad rectangle.
        std::pair<float, float> FreeSpotOutside(float x, float z, float padMinX, float padMaxX, float padMinZ, float padMaxZ) const;

    private:
        static gboolean OnSave(gpointer data);

        std::string m_path;
        std::vector<WorldObject> m_objects;
        int m_nextId{1};
        guint m_saveTimer{};
    };
}
