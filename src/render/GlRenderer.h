#pragma once

#include "GlBatch.h"
#include "Culling.h"
#include "GpuTimer.h"
#include "Instances.h"
#include "Shaders.h"
#include "TextAtlas.h"
#include "Thumbs.h"

#include <epoxy/gl.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // Turns GL's bottom-up RGBA rows into top-down 0x00RRGGBB pixels (cairo's
    // RGB24), `stride` bytes per output row.
    void FlipToRgb24(const uint8_t* rgba, int width, int height, uint8_t* out, int stride);

    // All GL work. Setters only stage data; uploads happen inside Render(), where
    // GtkGLArea has made the context current.
    class GlRenderer
    {
    public:
        // `useEs` picks GLSL ES 3.00 instead of GLSL 3.30.
        void Realize(bool useEs, bool profile);
        void Unrealize();

        // `ranges` box runs of the blocks, so runs out of view are not drawn.
        void SetBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges = {});
        // Replaces one range (after a block moved out of its box).
        void SetBlockRange(size_t index, const InstanceRange& range);
        // Replaces one instance; only the touched range is re-uploaded.
        void UpdateBlock(int index, const BlockInstance& block);
        void SetShadows(std::vector<ShadowInstance> shadows);
        void SetText(std::vector<QuadInstance> quads);
        void SetThumbs(std::vector<QuadInstance> quads);
        void SetTextAtlas(std::shared_ptr<TextImage> image);
        void SetThumbAtlas(std::shared_ptr<ThumbImage> image);

        // The live landscape: its own blocks, floor strips and labels, replaced wholesale.
        void SetLandBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges = {});
        void SetFlows(std::vector<FlowInstance> flows);
        void SetLandText(std::vector<QuadInstance> quads);
        void SetLandAtlas(std::shared_ptr<TextImage> image);

        // Draws into the currently bound framebuffer (the GLArea's), `width` x
        // `height` device pixels.
        void Render(const FrameParams& frame, int width, int height);

        // Saves the frame just presented (read back from the GLArea's own
        // framebuffer) as a PNG. Call right after Render().
        void Capture(const std::string& path, int width, int height);

    private:
        void SetCommonUniforms(const GlProgram& program, const FrameParams& frame);
        void UploadPending();
        void EnsureTargets(int width, int height);
        void UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels);
        void DrawQuads(InstanceBuffer<QuadInstance>& quads, GLuint texture, int mode);

        bool m_useEs{};
        bool m_realized{};

        GlProgram m_blockProgram, m_floorProgram, m_shadowProgram, m_quadProgram, m_skyProgram, m_flowProgram;
        GLuint m_emptyVao{};
        // The rounded box every block is an instance of.
        GLuint m_meshVbo{}, m_meshIbo{};
        GLsizei m_meshIndexCount{};

        InstanceBuffer<BlockInstance> m_blocks;
        InstanceBuffer<ShadowInstance> m_shadows;
        InstanceBuffer<QuadInstance> m_text;
        InstanceBuffer<QuadInstance> m_thumbs;
        InstanceBuffer<BlockInstance> m_landBlocks;
        std::vector<InstanceRange> m_blockRanges;
        std::vector<InstanceRange> m_landRanges;
        InstanceBuffer<FlowInstance> m_flows;
        InstanceBuffer<QuadInstance> m_landText;
        AtlasTexture<TextImage> m_textAtlas;
        AtlasTexture<ThumbImage> m_thumbAtlas;
        AtlasTexture<TextImage> m_landAtlas;

        GLuint m_msaaFbo{}, m_msaaColor{}, m_msaaDepth{};
        int m_targetWidth{}, m_targetHeight{};
        float m_anisotropy{};
        GpuTimer m_timer;
    };
}
