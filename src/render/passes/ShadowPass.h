#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <vector>

namespace Gibson
{
    // Soft rounded shadows lying on the floor under the blocks: the scene's and
    // the landscape's, each replaced on its own.
    class ShadowPass : public RenderPass
    {
    public:
        void SetShadows(std::vector<ShadowInstance> shadows) { m_shadows.Set(std::move(shadows)); }
        void SetLandShadows(std::vector<ShadowInstance> shadows) { m_landShadows.Set(std::move(shadows)); }

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override
        {
            m_shadows.Upload();
            m_landShadows.Upload();
        }
        void Draw(const FrameParams& frame) override;

    private:
        GlProgram m_program;
        InstanceBuffer<ShadowInstance> m_shadows;
        InstanceBuffer<ShadowInstance> m_landShadows;
    };
}
