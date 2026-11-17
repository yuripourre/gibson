#pragma once

#include <epoxy/gl.h>

namespace Gibson
{
    // A GLSL body without its #version line, which Link adds for desktop GL
    // or GLES.
    struct ShaderSource
    {
        const char* vertex;
        const char* fragment;
    };

    // Rounded blocks lit by the sun and the sky; floor; soft contact shadows;
    // textured quads (text, thumbnails, labels); the sky gradient; flowing strips.
    extern const ShaderSource BlockShader;
    extern const ShaderSource FloorShader;
    extern const ShaderSource ShadowShader;
    extern const ShaderSource GlowShader;
    extern const ShaderSource QuadShader;
    extern const ShaderSource SkyShader;
    extern const ShaderSource FlowShader;
    extern const ShaderSource ModelShader;
    extern const ShaderSource PacketShader;

    // A linked program and the locations of every uniform the shaders use
    // (-1 where a program has no such uniform).
    struct GlProgram
    {
        GLuint id{};
        GLint viewProj{-1}, eye{-1}, sunDir{-1}, skyDir{-1}, ground{-1}, fogColor{-1}, fog{-1};
        GLint floorColor{-1}, strength{-1}, mode{-1}, texture{-1};
        GLint invViewProj{-1}, skyTop{-1}, time{-1}, focus{-1}, floorGlow{-1};
        GLint additive{-1}, floorLine{-1}, floorPattern{-1}, rimLight{-1}, rimStrength{-1};
    };

    // Compiles and links `source` for GLSL ES 3.00 (`useEs`) or GLSL 3.30,
    // logging any errors. Needs a current GL context.
    GlProgram Link(const ShaderSource& source, bool useEs);
}
