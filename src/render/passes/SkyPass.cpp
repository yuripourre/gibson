#include "SkyPass.h"

#include "GlCommon.h"

namespace Gibson
{
    void SkyPass::Realize(bool useEs)
    {
        m_program = Link(SkyShader, useEs);
        glGenVertexArrays(1, &m_vao);
    }

    void SkyPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        glDeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }

    void SkyPass::Draw(const FrameParams& frame)
    {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        SetCommonUniforms(m_program, frame);
        const Mat4 inverse = Inverse(frame.viewProj);
        glUniformMatrix4fv(m_program.invViewProj, 1, GL_FALSE, inverse.m);
        glUniform3f(m_program.skyTop, frame.skyTop.x, frame.skyTop.y, frame.skyTop.z);
        glBindVertexArray(m_vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}
