#pragma once

#include "RenderPass.h"
#include "Shaders.h"

namespace Gibson
{
    // The sky's gradient, behind everything.
    class SkyPass : public RenderPass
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
