#include "PacketPass.h"

#include "GlCommon.h"

namespace Gibson
{
    namespace
    {
        // Two triangles for each of the cube's six faces.
        constexpr GLsizei CubeVertices = 36;
    }

    void PacketPass::SetFlows(const std::vector<FlowInstance>& flows)
    {
        std::vector<FlowInstance> pulses;
        for (const FlowInstance& flow : flows)
        {
            if (static_cast<FlowKind>(static_cast<int>(flow.params[1])) == FlowKind::Pulse)
            {
                pulses.push_back(flow);
            }
        }
        m_pulses.Set(std::move(pulses));
    }

    void PacketPass::Realize(bool useEs)
    {
        m_program = Link(PacketShader, useEs);
        m_pulses.Realize(FlowAttributes);
    }

    void PacketPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        m_pulses.Unrealize();
    }

    void PacketPass::Draw(const FrameParams& frame)
    {
        if (m_pulses.Count() == 0)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        glUniform1f(m_program.time, frame.time);
        m_pulses.Bind();
        UseLightBlending(frame);
        glDrawArraysInstanced(GL_TRIANGLES, 0, CubeVertices, m_pulses.Count());
        UseCoverBlending();
    }
}
