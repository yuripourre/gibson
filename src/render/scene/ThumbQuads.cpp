#include "ThumbQuads.h"

namespace Gibson
{
    namespace
    {
        constexpr float ThumbInset = 0.86f;
    }

    std::vector<QuadInstance> BuildThumbQuads(const Layout& layout, const EntryAnimations& anims, const std::vector<Thumb>& thumbs)
    {
        std::vector<QuadInstance> quads;
        quads.reserve(thumbs.size());
        for (const Thumb& thumb : thumbs)
        {
            const Item& item = layout.items[thumb.entry];
            const float grown = anims.Grown(static_cast<size_t>(thumb.entry));
            const float size = item.footprint * ThumbInset * grown;
            const float w = thumb.aspect >= 1 ? size : size * thumb.aspect;
            const float h = thumb.aspect >= 1 ? size / thumb.aspect : size;
            quads.push_back({{item.x, (item.top + anims[static_cast<size_t>(thumb.entry)].lift) * grown + 0.004f, item.z}, {w / 2, 0, 0},
                {0, 0, -h / 2}, {thumb.u0, thumb.v0, thumb.u1, thumb.v1}, {1, 1, 1, 1}});
        }
        return quads;
    }
}
