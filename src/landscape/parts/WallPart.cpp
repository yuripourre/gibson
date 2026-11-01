#include "WallPart.h"

#include "River.h"
#include "Wall.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    void WallPart::Update(const SystemSnapshot& s, LandContext&)
    {
        m_fill.resize(s.disks.size());
        m_io.resize(s.disks.size());
        for (size_t i = 0; i < s.disks.size(); ++i)
        {
            const Disk& disk = s.disks[i];
            Snap(m_fill[i], disk.total > 0 ? static_cast<float>(disk.used / disk.total) : 0, 0.005f);
            Snap(m_io[i], std::min(0.35f, static_cast<float>(std::log10(1 + disk.ioRate / 1e6)) * 0.15f), 0.07f);
        }
        Snap(m_stall, StallLevel(s.ioPressure), 0.05f);
    }

    void WallPart::Build(LandContext& context, LandGeometry& out) const
    {
        BuildWall(context.district, RiverNearEdge(context.district), context.snapshot->disks, m_fill, m_io, m_stall, context.snapshot->ioPressure, context.dark,
            out);
    }
}
