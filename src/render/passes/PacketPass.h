#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <vector>

namespace Gibson
{
    // Packets: a small glowing wireframe cube riding each pulse along its
    // trace. The cube's place comes from the pulse's own timing in the shader,
    // so it costs nothing on the CPU while it moves.
    class PacketPass : public RenderPass
    {
    public:
        // Keeps the pulses of `flows`.
        void SetFlows(const std::vector<FlowInstance>& flows);

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override { m_pulses.Upload(); }
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        InstanceBuffer<FlowInstance> m_pulses;
    };
}
