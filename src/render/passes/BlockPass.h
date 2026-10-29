#pragma once

#include "Culling.h"
#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"

#include <cstdint>
#include <vector>

namespace Gibson
{
    // The blocks: the folder's (or world's) and the landscape's, each an
    // instance of one rounded-box mesh, lit by the sun and the sky. Only
    // the runs whose boxes the view (and the fog) leave visible are drawn.
    class BlockPass : public RenderPass
    {
    public:
        // `ranges` box runs of the blocks, so runs out of view are not drawn.
        void SetBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges);
        // Replaces one instance; only the touched range is re-uploaded.
        void UpdateBlock(size_t index, const BlockInstance& block) { m_blocks.Update(index, block); }
        // Replaces one range (after a block moved out of its box).
        void SetBlockRange(size_t index, const InstanceRange& range);
        void SetLandBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges);

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override;
        void Draw(const FrameParams& frame) override;

        // Blocks drawn, and there were, in the last frame.
        uint32_t Drawn() const { return m_drawn; }
        uint32_t Total() const { return m_total; }

    private:
        GlProgram m_program;
        // The rounded box every block is an instance of.
        GLuint m_meshVbo{}, m_meshIbo{};
        GLsizei m_meshIndexCount{};
        InstanceBuffer<BlockInstance> m_blocks;
        InstanceBuffer<BlockInstance> m_landBlocks;
        std::vector<InstanceRange> m_blockRanges;
        std::vector<InstanceRange> m_landRanges;
        uint32_t m_drawn{}, m_total{};
    };
}
