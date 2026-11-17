#include "GlCommon.h"

#include "Geometry.h"

namespace Gibson
{
    void SetCommonUniforms(const GlProgram& p, const FrameParams& frame)
    {
        glUseProgram(p.id);
        glUniformMatrix4fv(p.viewProj, 1, GL_FALSE, frame.viewProj.m);
        glUniform3f(p.eye, frame.eye.x, frame.eye.y, frame.eye.z);
        glUniform3f(p.fogColor, frame.fogColor.x, frame.fogColor.y, frame.fogColor.z);
        glUniform2f(p.fog, frame.fogStart, frame.fogEnd);
        glUniform1f(p.additive, frame.palette->additiveLight ? 1.0f : 0.0f);
    }

    void SetLightUniforms(const GlProgram& p, const FrameParams& frame)
    {
        const Vec3 sun = SunDirection();
        const Vec3 ground = frame.palette->hemiGround;
        const Vec3 rim = frame.palette->rimLight;
        glUniform3f(p.sunDir, sun.x, sun.y, sun.z);
        glUniform3f(p.skyDir, SkyDirection.x, SkyDirection.y, SkyDirection.z);
        glUniform3f(p.ground, ground.x, ground.y, ground.z);
        glUniform3f(p.rimLight, rim.x, rim.y, rim.z);
        glUniform1f(p.rimStrength, frame.palette->rimStrength);
    }

    void UseLightBlending(const FrameParams& frame)
    {
        if (frame.palette->additiveLight)
        {
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        }
    }

    void UseCoverBlending()
    {
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    }

    void InstanceAttribute(GLuint location, GLint size, GLsizei stride, size_t offset)
    {
        glEnableVertexAttribArray(location);
        glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(location, 1);
    }

    void QuadAttributes(GLuint vbo, size_t base)
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        constexpr GLsizei stride = sizeof(QuadInstance);
        InstanceAttribute(0, 3, stride, base + offsetof(QuadInstance, center));
        InstanceAttribute(1, 3, stride, base + offsetof(QuadInstance, axisU));
        InstanceAttribute(2, 3, stride, base + offsetof(QuadInstance, axisV));
        InstanceAttribute(3, 4, stride, base + offsetof(QuadInstance, uv));
        InstanceAttribute(4, 4, stride, base + offsetof(QuadInstance, color));
        InstanceAttribute(5, 1, stride, base + offsetof(QuadInstance, billboard));
    }

    void ShadowAttributes(GLuint vbo, size_t base)
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        constexpr GLsizei stride = sizeof(ShadowInstance);
        InstanceAttribute(0, 2, stride, base + offsetof(ShadowInstance, center));
        InstanceAttribute(1, 2, stride, base + offsetof(ShadowInstance, halfSize));
        InstanceAttribute(2, 1, stride, base + offsetof(ShadowInstance, radius));
        InstanceAttribute(3, 1, stride, base + offsetof(ShadowInstance, opacity));
        InstanceAttribute(4, 1, stride, base + offsetof(ShadowInstance, blur));
        InstanceAttribute(5, 1, stride, base + offsetof(ShadowInstance, y));
    }

    void GlowAttributes(GLuint vbo, size_t base)
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        constexpr GLsizei stride = sizeof(GlowInstance);
        InstanceAttribute(0, 2, stride, base + offsetof(GlowInstance, center));
        InstanceAttribute(1, 2, stride, base + offsetof(GlowInstance, halfSize));
        InstanceAttribute(2, 1, stride, base + offsetof(GlowInstance, radius));
        InstanceAttribute(3, 1, stride, base + offsetof(GlowInstance, blur));
        InstanceAttribute(4, 4, stride, base + offsetof(GlowInstance, color));
        InstanceAttribute(5, 1, stride, base + offsetof(GlowInstance, y));
    }

    void FlowAttributes(GLuint vbo, size_t base)
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        constexpr GLsizei stride = sizeof(FlowInstance);
        InstanceAttribute(0, 4, stride, base + offsetof(FlowInstance, segment));
        InstanceAttribute(1, 4, stride, base + offsetof(FlowInstance, params));
        InstanceAttribute(2, 4, stride, base + offsetof(FlowInstance, color));
    }

    // The shared mesh's vertices, then the instance's position, scale and color.
    void BlockAttributes(GLuint meshVbo, GLuint meshIbo, GLuint vbo, size_t base)
    {
        glBindBuffer(GL_ARRAY_BUFFER, meshVbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, position)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, normal)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshIbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        constexpr GLsizei stride = sizeof(BlockInstance);
        InstanceAttribute(2, 3, stride, base + offsetof(BlockInstance, position));
        InstanceAttribute(3, 3, stride, base + offsetof(BlockInstance, scale));
        InstanceAttribute(4, 3, stride, base + offsetof(BlockInstance, color));
        InstanceAttribute(5, 1, stride, base + offsetof(BlockInstance, emissive));
    }
}
