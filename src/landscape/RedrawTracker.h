#pragma once

#include "LandParts.h"
#include "Sky.h"

#include <string>

namespace Gibson
{
    // Decides whether a rebuilt landscape needs drawing again: only when
    // something visible differs from what was last on screen. Values step
    // once per sample and are quantized, so jitter never gets this far.
    class RedrawTracker
    {
    public:
        // What is on screen now; call before rebuilding.
        void Remember(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey);
        // Whether the rebuilt geometry differs from what was remembered.
        bool Differs(const LandGeometry& geometry, const SkyColors& sky, const std::string& labelsKey) const;

    private:
        std::vector<BlockInstance> m_blocks;
        std::vector<ModelDrawBatch> m_models;
        std::vector<FlowInstance> m_flows;
        std::string m_labelsKey;
        SkyColors m_sky{};
    };
}
