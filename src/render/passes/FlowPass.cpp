#include "FlowPass.h"

#include "GlCommon.h"

#include <algorithm>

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

    void FlowPass::SetFlows(std::vector<FlowInstance> flows)
    {
        const auto rank = [](const FlowInstance& flow) {
            const auto kind = static_cast<FlowKind>(static_cast<int>(flow.params[1]));
            return kind == FlowKind::Mat ? 0 : kind == FlowKind::Water ? 1 : 2;
        };
        std::stable_sort(flows.begin(), flows.end(), [&](const FlowInstance& a, const FlowInstance& b) { return rank(a) < rank(b); });
        m_covering = static_cast<GLsizei>(std::find_if(flows.begin(), flows.end(), [&](const FlowInstance& flow) { return rank(flow) == 2; }) - flows.begin());
        m_flows.Set(std::move(flows));
    }

    void FlowPass::Draw(const FrameParams& frame)
    {
        const GLsizei count = m_flows.Count();
        if (count == 0)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        glUniform1f(m_program.time, frame.time);
        const GLsizei covering = std::min(m_covering, count);
        if (covering > 0)
        {
            m_flows.Bind();
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, covering);
        }
        if (count > covering)
        {
            m_flows.BindFrom(static_cast<size_t>(covering));
            UseLightBlending(frame);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count - covering);
            UseCoverBlending();
        }
    }
}
