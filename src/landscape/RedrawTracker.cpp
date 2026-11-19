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

        // A tint change is visible (the lamp on a service robot's helmet). Positions too.
        bool SameModels(const std::vector<ModelDrawBatch>& a, const std::vector<ModelDrawBatch>& b)
        {
            if (a.size() != b.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (a[i].mesh != b[i].mesh || !SameBytes(a[i].instances, b[i].instances))
                {
                    return false;
                }
            }
            return true;
        }
    }

    void RedrawTracker::Remember(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey)
    {
        m_blocks = geometry.blocks;
        m_models = geometry.models;
        m_flows = geometry.flows;
        m_labelsKey = labelsKey;
        m_sky = sky;
    }

    bool RedrawTracker::Differs(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey) const
    {
        return !SameBytes(m_blocks, geometry.blocks) || !SameModels(m_models, geometry.models) || !SameBytes(m_flows, geometry.flows) || m_labelsKey != labelsKey ||
            !SameColor(m_sky.horizon, sky.horizon) || !SameColor(m_sky.zenith, sky.zenith);
    }
}
