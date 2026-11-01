#include "ThumbQuads.h"

namespace Gibson
{
    namespace
    {
        constexpr float ThumbInset = 0.86f;
        // Same lift as app icons on the landscape buildings.
        constexpr float IconLift = 0.05f;
    }

    std::vector<QuadInstance> BuildThumbQuads(const Layout& layout, const EntryAnimations& anims, const std::vector<Thumb>& thumbs,
        const std::vector<Entry>& entries, const FormatRegistry& formats)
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
            const float top = (item.top + anims[static_cast<size_t>(thumb.entry)].lift) * grown;
            const Entry& entry = entries[static_cast<size_t>(thumb.entry)];
            if (formats.Of(entry).traits.Runs())
            {
                quads.push_back({{item.x, top + IconLift + h / 2, item.z}, {w / 2, 0, 0}, {0, h / 2, 0},
                    {thumb.u0, thumb.v0, thumb.u1, thumb.v1}, {1, 1, 1, 1}, BillboardQuad});
            }
            else
            {
                quads.push_back({{item.x, top + 0.004f, item.z}, {w / 2, 0, 0}, {0, 0, -h / 2},
                    {thumb.u0, thumb.v0, thumb.u1, thumb.v1}, {1, 1, 1, 1}});
            }
        }
        return quads;
    }
}
