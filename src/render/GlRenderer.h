#pragma once

#include "Culling.h"
#include "GpuTimer.h"
#include "Instances.h"
#include "TextAtlas.h"
#include "Thumbs.h"
#include "passes/ModelPass.h"
#include "passes/BlockPass.h"
#include "passes/FloorPass.h"
#include "passes/FlowPass.h"
#include "passes/PacketPass.h"
#include "passes/MsaaTarget.h"
#include "passes/QuadPass.h"
#include "passes/GlowPass.h"
#include "passes/ShadowPass.h"
#include "passes/SkyPass.h"

#include <epoxy/gl.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Turns GL's bottom-up RGBA rows into top-down 0x00RRGGBB pixels (cairo's
    // RGB24), `stride` bytes per output row.
    void FlipToRgb24(const uint8_t* rgba, int width, int height, uint8_t* out, int stride);

    // Draws a frame as a list of passes (under passes/): the opaque ones (sky,
    // floor, blocks), then those blended over them (shadows, floor strips,
    // textured quads), into a multisampled target resolved into the GLArea.
    // Setters only stage data, forwarded to the pass that draws it; uploads
    // happen inside Render(), where GtkGLArea has made the context current.
    class GlRenderer
    {
    public:
        GlRenderer();
        GlRenderer(const GlRenderer&) = delete;
        GlRenderer& operator=(const GlRenderer&) = delete;

        // `useEs` picks GLSL ES 3.00 instead of GLSL 3.30.
        void Realize(bool useEs, bool profile);
        void Unrealize();

        // `ranges` box runs of the blocks, so runs out of view are not drawn.
        void SetBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges = {}) { m_blocks.SetBlocks(std::move(blocks), std::move(ranges)); }
        // Replaces one instance; only the touched range is re-uploaded.
        void UpdateBlock(int index, const BlockInstance& block) { m_blocks.UpdateBlock(static_cast<size_t>(index), block); }
        // Replaces one range (after a block moved out of its box).
        void SetBlockRange(size_t index, const InstanceRange& range) { m_blocks.SetBlockRange(index, range); }
        void SetModels(std::vector<ModelDrawBatch> batches) { m_models.SetBatches(std::move(batches)); }
        void UpdateModel(size_t batch, size_t index, const ModelInstance& instance) { m_models.UpdateInstance(batch, index, instance); }
        void SetShadows(std::vector<ShadowInstance> shadows) { m_shadows.SetShadows(std::move(shadows)); }
        void SetText(std::vector<QuadInstance> quads) { m_quads.SetText(std::move(quads)); }
        void SetThumbs(std::vector<QuadInstance> quads) { m_quads.SetThumbs(std::move(quads)); }
        void SetTextAtlas(std::shared_ptr<TextImage> image) { m_quads.SetTextAtlas(std::move(image)); }
        void SetThumbAtlas(std::shared_ptr<ThumbImage> image) { m_quads.SetThumbAtlas(std::move(image)); }

        // The live landscape: its own blocks, floor strips and labels, replaced wholesale.
        void SetLandBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges = {}) { m_blocks.SetLandBlocks(std::move(blocks), std::move(ranges)); }
        void SetLandModels(std::vector<ModelDrawBatch> batches) { m_landModels.SetBatches(std::move(batches)); }
        void SetLandShadows(std::vector<ShadowInstance> shadows) { m_shadows.SetLandShadows(std::move(shadows)); }
        void SetGlows(std::vector<GlowInstance> glows) { m_glows.SetGlows(std::move(glows)); }
        void SetFlows(std::vector<FlowInstance> flows)
        {
            m_packets.SetFlows(flows);
            m_flows.SetFlows(std::move(flows));
        }
        void SetLandText(std::vector<QuadInstance> quads) { m_quads.SetLandText(std::move(quads)); }
        void SetLandIcons(std::vector<QuadInstance> quads) { m_quads.SetLandIcons(std::move(quads)); }
        void SetLandIconAtlas(std::shared_ptr<ThumbImage> image) { m_quads.SetLandIconAtlas(std::move(image)); }
        void SetLandAtlas(std::shared_ptr<TextImage> image) { m_quads.SetLandAtlas(std::move(image)); }
        void SetPreviewQuad(int slot, std::optional<QuadInstance> quad) { m_quads.SetPreviewQuad(slot, quad); }
        void SetPreviewImage(int slot, std::shared_ptr<ThumbImage> image) { m_quads.SetPreviewImage(slot, std::move(image)); }

        // Draws into the currently bound framebuffer (the GLArea's), `width` x
        // `height` device pixels.
        void Render(const FrameParams& frame, int width, int height);
        // A weak computer: no multisampling, and a smaller image stretched to the window.
        void SetLowPower(bool lowPower) { m_target.SetLowPower(lowPower); }

        // Saves the frame just presented (read back from the GLArea's own
        // framebuffer) as a PNG. Call right after Render().
        void Capture(const std::string& path, int width, int height);

    private:
        SkyPass m_sky;
        FloorPass m_floor;
        BlockPass m_blocks;
        ModelPass m_models;
        ModelPass m_landModels;
        ShadowPass m_shadows;
        GlowPass m_glows;
        FlowPass m_flows;
        PacketPass m_packets;
        QuadPass m_quads;
        // In drawing order.
        std::vector<RenderPass*> m_opaque;
        std::vector<RenderPass*> m_blended;

        MsaaTarget m_target;
        bool m_realized{};
        GpuTimer m_timer;
    };
}
