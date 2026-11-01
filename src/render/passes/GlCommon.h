#pragma once

// Small GL helpers the passes share.

#include "Instances.h"
#include "Shaders.h"

#include <epoxy/gl.h>

#include <cstddef>

namespace Gibson
{
    // The light from the sky, for the blocks' hemisphere lighting.
    inline const Vec3 SkyDirection = Normalize({-0.2f, 1.0f, 0.35f});

    // Uses `program` and sets what every shader takes: view, eye and fog.
    void SetCommonUniforms(const GlProgram& program, const FrameParams& frame);

    // A float attribute read once per instance, `offset` bytes into each.
    void InstanceAttribute(GLuint location, GLint size, GLsizei stride, size_t offset);

    // Each instance type's attributes, reading from byte `base` of `vbo`.
    void QuadAttributes(GLuint vbo, size_t base);
    void ShadowAttributes(GLuint vbo, size_t base);
    void GlowAttributes(GLuint vbo, size_t base);
    void FlowAttributes(GLuint vbo, size_t base);
    // The shared mesh's vertices, then the instance's position, scale and color.
    void BlockAttributes(GLuint meshVbo, GLuint meshIbo, GLuint vbo, size_t base);
}
