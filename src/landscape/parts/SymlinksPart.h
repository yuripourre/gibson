#pragma once

#include "LandPart.h"

#include <vector>

namespace Gibson
{
    // A symlink in the world and the object it points at.
    struct LinkMark
    {
        float x0, z0, x1, z1;
    };

    // Symlinks point at their targets with a dashed line.
    class SymlinksPart : public LandPart
    {
    public:
        void Set(std::vector<LinkMark> links) { m_links = std::move(links); }
        void Update(const SystemSnapshot&, LandContext&) override {}
        void Build(LandContext& context, LandGeometry& out) const override;
        bool NeedsSnapshot() const override { return false; }

    private:
        std::vector<LinkMark> m_links;
    };
}
