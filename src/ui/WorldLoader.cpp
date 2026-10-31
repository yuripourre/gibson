#include "WorldLoader.h"

#include "Places.h"

#include <unordered_set>

namespace Gibson
{
    std::vector<std::string> WorldLoader::ModelKeys(const std::vector<WorldObject>& objects)
    {
        std::vector<std::string> keys;
        std::unordered_set<std::string> seen;
        for (const WorldObject& object : objects)
        {
            if (!object.model.empty() && seen.insert(object.model).second)
            {
                keys.push_back(object.model);
            }
        }
        return keys;
    }

    void WorldLoader::Stat(const std::vector<WorldObject>& objects, std::function<void(std::vector<Entry>)> done)
    {
        m_app.fs.stats.Stat(PathTargets(objects, m_app.world.Kinds()), std::move(done));
    }

    WorldEntries WorldLoader::Scene(const std::vector<WorldObject>& objects, std::vector<Entry> stats) const
    {
        return WorldScene(objects, std::move(stats), m_app.config.root, m_app.formats, m_app.world.Kinds());
    }

    void WorldLoader::LoadModels(WorldEntries world, const std::vector<WorldObject>& objects, std::function<bool()> current, Done done)
    {
        const std::vector<std::string> keys = ModelKeys(objects);
        if (keys.empty())
        {
            done(std::move(world));
            return;
        }
        m_app.models.Load(keys, [current = std::move(current), done = std::move(done), world = std::move(world)](auto meshes) mutable {
            if (current && !current())
            {
                return;
            }
            AttachMeshes(world.entries, meshes);
            done(std::move(world));
        });
    }

    void WorldLoader::Load(std::vector<WorldObject> objects, std::function<bool()> current, Done done)
    {
        Stat(objects, [this, objects, current, done = std::move(done)](std::vector<Entry> stats) mutable {
            if (current && !current())
            {
                return;
            }
            WorldEntries world = Scene(objects, std::move(stats));
            LoadModels(std::move(world), objects, std::move(current), std::move(done));
        });
    }
}
