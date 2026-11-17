#include "GlRenderer.h"

#include <cairo.h>

#include <iostream>

namespace Gibson
{
    void FlipToRgb24(const uint8_t* rgba, int width, int height, uint8_t* out, int stride)
    {
        for (int y = 0; y < height; ++y)
        {
            // GL rows are bottom-up.
            const uint8_t* src = rgba + static_cast<size_t>(height - 1 - y) * width * 4;
            auto* dst = reinterpret_cast<uint32_t*>(out + static_cast<size_t>(y) * stride);
            for (int x = 0; x < width; ++x)
            {
                dst[x] = (uint32_t{src[x * 4]} << 16) | (uint32_t{src[x * 4 + 1]} << 8) | src[x * 4 + 2];
            }
        }
    }

    GlRenderer::GlRenderer()
        : m_opaque{&m_sky, &m_floor, &m_blocks, &m_models, &m_landModels}
        , m_blended{&m_shadows, &m_glows, &m_flows, &m_quads}
    {
    }

    void GlRenderer::Realize(bool useEs, bool profile)
    {
        for (RenderPass* pass : m_opaque)
        {
            pass->Realize(useEs);
        }
        for (RenderPass* pass : m_blended)
        {
            pass->Realize(useEs);
        }
        m_timer.Realize(useEs, profile);
        m_realized = true;
    }

    void GlRenderer::Unrealize()
    {
        if (!m_realized)
        {
            return;
        }
        for (RenderPass* pass : m_opaque)
        {
            pass->Unrealize();
        }
        for (RenderPass* pass : m_blended)
        {
            pass->Unrealize();
        }
        m_target.Unrealize();
        m_timer.Unrealize();
        m_realized = false;
    }

    void GlRenderer::Render(const FrameParams& frame, int width, int height)
    {
        GLint areaFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &areaFbo);
        m_timer.BeginFrame();

        for (RenderPass* pass : m_opaque)
        {
            pass->Upload();
        }
        for (RenderPass* pass : m_blended)
        {
            pass->Upload();
        }

        m_target.Begin(width, height);
        glClearColor(frame.fogColor.x, frame.fogColor.y, frame.fogColor.z, 1);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);

        for (RenderPass* pass : m_opaque)
        {
            pass->Draw(frame);
        }
        m_timer.NoteBlocks(m_blocks.Drawn(), m_blocks.Total());

        // The rest blends and leaves depth untouched. Destination alpha stays 1
        // so GTK composites the area as opaque.
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        for (RenderPass* pass : m_blended)
        {
            pass->Draw(frame);
        }

        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        m_target.Resolve(static_cast<GLuint>(areaFbo), width, height);
        m_timer.EndFrame();
    }

    void GlRenderer::Capture(const std::string& path, int width, int height)
    {
        GLint areaFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &areaFbo);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(areaFbo));
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());

        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        cairo_surface_flush(surface);
        FlipToRgb24(rgba.data(), width, height, cairo_image_surface_get_data(surface), cairo_image_surface_get_stride(surface));
        cairo_surface_mark_dirty(surface);
        cairo_surface_write_to_png(surface, path.c_str());
        cairo_surface_destroy(surface);
        std::cout << "captured " << path << " (" << width << "x" << height << ")" << std::endl;
    }
}
