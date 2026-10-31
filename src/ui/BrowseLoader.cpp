#include "BrowseLoader.h"

#include <iostream>

namespace Gibson
{
    void BrowseLoader::Load(BrowseRequest request, std::function<bool()> current, Done done)
    {
        auto shared = std::make_shared<BrowseRequest>(std::move(request));
        m_world.Stat(shared->objects, [this, shared, current, done](std::vector<Entry> stats) {
            if (!current())
            {
                return;
            }
            m_app.fs.lister.List(shared->uri, m_app.config.showHidden, m_app.config.maxItems,
                [this, shared, current, done, stats = std::move(stats)](std::shared_ptr<Listing> listing, const std::string& error) mutable {
                    if (!current())
                    {
                        return;
                    }
                    if (!listing)
                    {
                        done(std::nullopt, error);
                        return;
                    }
                    if (listing->truncated)
                    {
                        std::cerr << shared->uri << ": showing the first " << listing->entries.size() << " entries" << std::endl;
                    }
                    WorldEntries world = m_world.Scene(shared->objects, std::move(stats));
                    m_world.LoadModels(std::move(world), shared->objects, current, [this, shared, listing, done](WorldEntries ready) {
                        done(ComposeBrowseScene(std::move(ready), std::move(listing->entries), shared->up, shared->padCenterX, shared->padBackZ,
                                 shared->objects, m_app.formats, m_app.world.Kinds()),
                            {});
                    });
                });
        });
    }
}
