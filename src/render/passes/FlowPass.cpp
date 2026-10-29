#include "FlowPass.h"

#include "GlCommon.h"

namespace Gibson
{
    void FlowPass::Realize(bool useEs)
    {
        m_program = Link(FlowShader, useEs);
        m_flows.Realize(FlowAttributes);
    }

    void FlowPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        m_flows.Unrealize();
    }

    void FlowPass::Draw(const FrameParams& frame)
    {
        if (m_flows.Count() == 0)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        glUniform1f(m_program.time, frame.time);
        m_flows.Bind();
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_flows.Count());
    }
}
