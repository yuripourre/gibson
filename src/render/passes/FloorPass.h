#pragma once

#include "RenderPass.h"
#include "Shaders.h"

namespace Gibson
{
    // The floor, fading into the fog; writes depth so text and shadows sit on it.
    class FloorPass : public RenderPass
    {
    public:
        void Realize(bool useEs) override;
        void Unrealize() override;
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        GLuint m_vao{};
    };
}
