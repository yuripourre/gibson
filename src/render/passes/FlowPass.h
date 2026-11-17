#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <vector>

namespace Gibson
{
    // Strips lying on the floor: water, traces, pulses and dashes.
    class FlowPass : public RenderPass
    {
    public:
        // Covering flows (mats, water) are drawn first, then the lights over them.
        void SetFlows(std::vector<FlowInstance> flows);

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override { m_flows.Upload(); }
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        InstanceBuffer<FlowInstance> m_flows;
        // How many of them, from the first, cover rather than light.
        GLsizei m_covering{};
    };
}
