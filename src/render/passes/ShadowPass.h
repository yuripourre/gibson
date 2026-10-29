#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <vector>

namespace Gibson
{
    // Soft rounded shadows lying on the floor under the blocks.
    class ShadowPass : public RenderPass
    {
    public:
        void SetShadows(std::vector<ShadowInstance> shadows) { m_shadows.Set(std::move(shadows)); }

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override { m_shadows.Upload(); }
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        InstanceBuffer<ShadowInstance> m_shadows;
    };
}
