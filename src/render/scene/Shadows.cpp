#include "Shadows.h"

#include <algorithm>

namespace Gibson
{
    std::vector<ShadowInstance> BuildShadows(const Layout& layout, const EntryAnimations& anims)
    {
        const Vec3 sun = SunDirection();
        const float dx = -sun.x / sun.y;
        const float dz = -sun.z / sun.y;

        std::vector<ShadowInstance> shadows;
        shadows.reserve(layout.items.size());
        for (const Item& item : layout.items)
        {
            const float grown = anims.Grown(static_cast<size_t>(item.index));
            if (grown <= 0.01f)
            {
                continue;
            }
            const float height = (item.top + anims[static_cast<size_t>(item.index)].lift) * grown;
            const float reach = height * 0.3f;
            const float half = item.footprint / 2 * grown;
            shadows.push_back({{item.x + dx * reach, item.z + dz * reach},
                {half, half},
                item.footprint * 0.16f * grown,
                std::min(1.0f, 0.55f + height * 0.12f),
                0.18f + height * 0.18f});
        }
        return shadows;
    }
}
