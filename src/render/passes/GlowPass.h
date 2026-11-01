#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <vector>

namespace Gibson
{
    // Colored light lying on the floor around whatever shines.
    class GlowPass : public RenderPass
    {
    public:
        void SetGlows(std::vector<GlowInstance> glows) { m_glows.Set(std::move(glows)); }

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override { m_glows.Upload(); }
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        InstanceBuffer<GlowInstance> m_glows;
    };
}
