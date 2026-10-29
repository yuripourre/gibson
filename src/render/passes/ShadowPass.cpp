#include "ShadowPass.h"

#include "GlCommon.h"
#include "Theme.h"

namespace Gibson
{
    void ShadowPass::Realize(bool useEs)
    {
        m_program = Link(ShadowShader, useEs);
        m_shadows.Realize(ShadowAttributes);
    }

    void ShadowPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        m_shadows.Unrealize();
    }

    void ShadowPass::Draw(const FrameParams& frame)
    {
        if (m_shadows.Count() == 0)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        glUniform1f(m_program.strength, frame.palette->shadowStrength);
        m_shadows.Bind();
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_shadows.Count());
    }
}
