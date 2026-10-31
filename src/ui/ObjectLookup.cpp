#include "ObjectLookup.h"

namespace Gibson
{
    const WorldObject* ObjectForUri(const AppContext& app, const std::string& uri)
    {
        const int index = app.scene.IndexOf(uri);
        if (index >= 0 && !app.scene.IsPadEntry(index))
        {
            return app.world.Find(app.scene.Entries()[static_cast<size_t>(index)].id);
        }
        return app.world.FindTarget(uri);
    }
}
