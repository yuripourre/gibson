#include "RedrawTracker.h"

#include <cstring>

namespace Gibson
{
    namespace
    {
        // Instances are plain data: equal when their bytes are.
        template <typename T>
        bool SameBytes(const std::vector<T>& a, const std::vector<T>& b)
        {
            return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
        }

        bool SameColor(Vec3 a, Vec3 b)
        {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        }
    }

    void RedrawTracker::Remember(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey)
    {
        m_blocks = geometry.blocks;
        m_flows = geometry.flows;
        m_labelsKey = labelsKey;
        m_sky = sky;
    }

    bool RedrawTracker::Differs(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey) const
    {
        return !SameBytes(m_blocks, geometry.blocks) || !SameBytes(m_flows, geometry.flows) || m_labelsKey != labelsKey ||
            !SameColor(m_sky.horizon, sky.horizon) || !SameColor(m_sky.zenith, sky.zenith);
    }
}
