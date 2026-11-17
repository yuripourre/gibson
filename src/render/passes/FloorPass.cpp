#include "FloorPass.h"

#include "GlCommon.h"

namespace Gibson
{
    void FloorPass::Realize(bool useEs)
    {
        m_program = Link(FloorShader, useEs);
        glGenVertexArrays(1, &m_vao);
    }

    void FloorPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        glDeleteVertexArrays(1, &m_vao);
        m_vao = 0;
    }

    void FloorPass::Draw(const FrameParams& frame)
    {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        SetCommonUniforms(m_program, frame);
        const Vec3 floor = frame.palette->floor;
        glUniform3f(m_program.floorColor, floor.x, floor.y, floor.z);
        glUniform3f(m_program.focus, frame.focus.x, frame.focus.y, frame.focus.z);
        glUniform1f(m_program.floorGlow, frame.palette->floorGlow);
        const Vec3 line = frame.palette->floorLine;
        glUniform3f(m_program.floorLine, line.x, line.y, line.z);
        glUniform1f(m_program.floorPattern, frame.palette->floorPattern);
        glBindVertexArray(m_vao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}
