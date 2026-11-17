#include "GlowPass.h"

#include "GlCommon.h"

namespace Gibson
{
    void GlowPass::Realize(bool useEs)
    {
        m_program = Link(GlowShader, useEs);
        m_glows.Realize(GlowAttributes);
    }

    void GlowPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        m_glows.Unrealize();
    }

    void GlowPass::Draw(const FrameParams& frame)
    {
        if (m_glows.Count() == 0)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        m_glows.Bind();
        UseLightBlending(frame);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_glows.Count());
        UseCoverBlending();
    }
}
