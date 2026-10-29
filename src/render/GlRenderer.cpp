#include "GlRenderer.h"

#include "Culling.h"
#include "Geometry.h"

#include <cairo.h>

#include <algorithm>
#include <cstddef>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int MaxSamples = 4;
        // Past the fog's end everything is fog; a little slack for the blend.
        constexpr float CullSlack = 2;
        const Vec3 SkyDirection = Normalize({-0.2f, 1.0f, 0.35f});

        void InstanceAttribute(GLuint location, GLint size, GLsizei stride, size_t offset)
        {
            glEnableVertexAttribArray(location);
            glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offset));
            glVertexAttribDivisor(location, 1);
        }

        void QuadAttributes(GLuint vbo, size_t base)
        {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            constexpr GLsizei stride = sizeof(QuadInstance);
            InstanceAttribute(0, 3, stride, base + offsetof(QuadInstance, center));
            InstanceAttribute(1, 3, stride, base + offsetof(QuadInstance, axisU));
            InstanceAttribute(2, 3, stride, base + offsetof(QuadInstance, axisV));
            InstanceAttribute(3, 4, stride, base + offsetof(QuadInstance, uv));
            InstanceAttribute(4, 4, stride, base + offsetof(QuadInstance, color));
        }

        void ShadowAttributes(GLuint vbo, size_t base)
        {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            constexpr GLsizei stride = sizeof(ShadowInstance);
            InstanceAttribute(0, 2, stride, base + offsetof(ShadowInstance, center));
            InstanceAttribute(1, 2, stride, base + offsetof(ShadowInstance, halfSize));
            InstanceAttribute(2, 1, stride, base + offsetof(ShadowInstance, radius));
            InstanceAttribute(3, 1, stride, base + offsetof(ShadowInstance, opacity));
            InstanceAttribute(4, 1, stride, base + offsetof(ShadowInstance, blur));
        }

        void FlowAttributes(GLuint vbo, size_t base)
        {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            constexpr GLsizei stride = sizeof(FlowInstance);
            InstanceAttribute(0, 4, stride, base + offsetof(FlowInstance, segment));
            InstanceAttribute(1, 4, stride, base + offsetof(FlowInstance, params));
            InstanceAttribute(2, 4, stride, base + offsetof(FlowInstance, color));
        }

        // The shared mesh's vertices, then the instance's position, scale and color.
        void BlockAttributes(GLuint meshVbo, GLuint meshIbo, GLuint vbo, size_t base)
        {
            glBindBuffer(GL_ARRAY_BUFFER, meshVbo);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, position)));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<const void*>(offsetof(MeshVertex, normal)));
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, meshIbo);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            constexpr GLsizei stride = sizeof(BlockInstance);
            InstanceAttribute(2, 3, stride, base + offsetof(BlockInstance, position));
            InstanceAttribute(3, 3, stride, base + offsetof(BlockInstance, scale));
            InstanceAttribute(4, 3, stride, base + offsetof(BlockInstance, color));
        }
    }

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

    void GlRenderer::Realize(bool useEs, bool profile)
    {
        m_useEs = useEs;
        m_blockProgram = Link(BlockShader, useEs);
        m_floorProgram = Link(FloorShader, useEs);
        m_shadowProgram = Link(ShadowShader, useEs);
        m_quadProgram = Link(QuadShader, useEs);
        m_skyProgram = Link(SkyShader, useEs);
        m_flowProgram = Link(FlowShader, useEs);

        glGenVertexArrays(1, &m_emptyVao);

        const Mesh mesh = RoundedBox();
        m_meshIndexCount = static_cast<GLsizei>(mesh.indices.size());
        glGenBuffers(1, &m_meshVbo);
        glGenBuffers(1, &m_meshIbo);
        glBindBuffer(GL_ARRAY_BUFFER, m_meshVbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(MeshVertex)), mesh.vertices.data(), GL_STATIC_DRAW);
        // Filled through the array target: the element binding belongs to a vertex array.
        glBindBuffer(GL_ARRAY_BUFFER, m_meshIbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint16_t)), mesh.indices.data(), GL_STATIC_DRAW);

        // Folder blocks and landscape blocks share the mesh, each with its own instances.
        const auto blocks = [this](GLuint vbo, size_t base) { BlockAttributes(m_meshVbo, m_meshIbo, vbo, base); };
        m_blocks.Realize(blocks);
        m_landBlocks.Realize(blocks);
        m_flows.Realize(FlowAttributes);
        m_shadows.Realize(ShadowAttributes);
        for (InstanceBuffer<QuadInstance>* quads : {&m_text, &m_thumbs, &m_landText})
        {
            quads->Realize(QuadAttributes);
        }
        glBindVertexArray(0);

        // Atlases already uploaded went with the old context.
        glGenTextures(1, &m_textAtlas.texture);
        glGenTextures(1, &m_thumbAtlas.texture);
        glGenTextures(1, &m_landAtlas.texture);
        m_textAtlas.ready = m_thumbAtlas.ready = m_landAtlas.ready = false;
        if (!useEs ? epoxy_gl_version() >= 46 || epoxy_has_gl_extension("GL_ARB_texture_filter_anisotropic") ||
                         epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic")
                   : epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic"))
        {
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m_anisotropy);
            m_anisotropy = std::min(m_anisotropy, 8.0f);
        }

        m_timer.Realize(useEs, profile);
        m_targetWidth = m_targetHeight = 0;
        m_realized = true;
    }

    void GlRenderer::Unrealize()
    {
        if (!m_realized)
        {
            return;
        }
        for (GLuint program : {m_blockProgram.id, m_floorProgram.id, m_shadowProgram.id, m_quadProgram.id, m_skyProgram.id, m_flowProgram.id})
        {
            glDeleteProgram(program);
        }
        glDeleteVertexArrays(1, &m_emptyVao);
        const GLuint buffers[] = {m_meshVbo, m_meshIbo};
        glDeleteBuffers(2, buffers);
        m_blocks.Unrealize();
        m_landBlocks.Unrealize();
        m_flows.Unrealize();
        m_shadows.Unrealize();
        for (InstanceBuffer<QuadInstance>* quads : {&m_text, &m_thumbs, &m_landText})
        {
            quads->Unrealize();
        }
        const GLuint textures[] = {m_textAtlas.texture, m_thumbAtlas.texture, m_landAtlas.texture};
        glDeleteTextures(3, textures);
        glDeleteFramebuffers(1, &m_msaaFbo);
        const GLuint renderbuffers[] = {m_msaaColor, m_msaaDepth};
        glDeleteRenderbuffers(2, renderbuffers);
        m_timer.Unrealize();
        m_msaaFbo = m_msaaColor = m_msaaDepth = 0;
        m_realized = false;
    }

    void GlRenderer::SetBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges)
    {
        m_blocks.Set(std::move(blocks));
        m_blockRanges = std::move(ranges);
    }

    void GlRenderer::SetBlockRange(size_t index, const InstanceRange& range)
    {
        if (index < m_blockRanges.size())
        {
            m_blockRanges[index] = range;
        }
    }
    void GlRenderer::UpdateBlock(int index, const BlockInstance& block) { m_blocks.Update(static_cast<size_t>(index), block); }
    void GlRenderer::SetShadows(std::vector<ShadowInstance> shadows) { m_shadows.Set(std::move(shadows)); }
    void GlRenderer::SetText(std::vector<QuadInstance> quads) { m_text.Set(std::move(quads)); }
    void GlRenderer::SetThumbs(std::vector<QuadInstance> quads) { m_thumbs.Set(std::move(quads)); }
    void GlRenderer::SetTextAtlas(std::shared_ptr<TextImage> image) { m_textAtlas.pending = std::move(image); }
    void GlRenderer::SetThumbAtlas(std::shared_ptr<ThumbImage> image) { m_thumbAtlas.pending = std::move(image); }
    void GlRenderer::SetLandBlocks(std::vector<BlockInstance> blocks, std::vector<InstanceRange> ranges)
    {
        m_landBlocks.Set(std::move(blocks));
        m_landRanges = std::move(ranges);
    }
    void GlRenderer::SetFlows(std::vector<FlowInstance> flows) { m_flows.Set(std::move(flows)); }
    void GlRenderer::SetLandText(std::vector<QuadInstance> quads) { m_landText.Set(std::move(quads)); }
    void GlRenderer::SetLandAtlas(std::shared_ptr<TextImage> image) { m_landAtlas.pending = std::move(image); }

    void GlRenderer::UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels)
    {
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, format == GL_RED ? GL_R8 : GL_RGBA8, width, height, 0, format, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (m_anisotropy > 1)
        {
            glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, m_anisotropy);
        }
    }

    void GlRenderer::UploadPending()
    {
        m_blocks.Upload();
        m_shadows.Upload();
        m_text.Upload();
        m_thumbs.Upload();
        m_landBlocks.Upload();
        m_flows.Upload();
        m_landText.Upload();
        for (AtlasTexture<TextImage>* atlas : {&m_landAtlas, &m_textAtlas})
        {
            if (atlas->pending)
            {
                UploadTexture(atlas->texture, GL_RED, atlas->pending->width, atlas->pending->height, atlas->pending->pixels.data());
                atlas->pending.reset();
                atlas->ready = true;
            }
        }
        if (m_thumbAtlas.pending)
        {
            UploadTexture(m_thumbAtlas.texture, GL_RGBA, m_thumbAtlas.pending->width, m_thumbAtlas.pending->height,
                m_thumbAtlas.pending->rgba.data());
            m_thumbAtlas.pending.reset();
            m_thumbAtlas.ready = true;
        }
    }

    void GlRenderer::EnsureTargets(int width, int height)
    {
        if (width == m_targetWidth && height == m_targetHeight && m_msaaFbo)
        {
            return;
        }
        m_targetWidth = width;
        m_targetHeight = height;

        GLint maxSamples = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
        const GLsizei samples = std::min(MaxSamples, static_cast<int>(maxSamples));

        if (!m_msaaFbo)
        {
            glGenFramebuffers(1, &m_msaaFbo);
            glGenRenderbuffers(1, &m_msaaColor);
            glGenRenderbuffers(1, &m_msaaDepth);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, m_msaaColor);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER, m_msaaDepth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, m_msaaFbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_msaaColor);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_msaaDepth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            std::cerr << "MSAA framebuffer incomplete" << std::endl;
        }
    }

    void GlRenderer::SetCommonUniforms(const GlProgram& p, const FrameParams& frame)
    {
        glUseProgram(p.id);
        glUniformMatrix4fv(p.viewProj, 1, GL_FALSE, frame.viewProj.m);
        glUniform3f(p.eye, frame.eye.x, frame.eye.y, frame.eye.z);
        const Vec3 fog = frame.fogColor;
        glUniform3f(p.fogColor, fog.x, fog.y, fog.z);
        glUniform2f(p.fog, frame.fogStart, frame.fogEnd);
    }

    void GlRenderer::DrawQuads(InstanceBuffer<QuadInstance>& quads, GLuint texture, int mode)
    {
        glUniform1i(m_quadProgram.mode, mode);
        glBindTexture(GL_TEXTURE_2D, texture);
        quads.Bind();
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, quads.Count());
    }

    void GlRenderer::Render(const FrameParams& frame, int width, int height)
    {
        GLint areaFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &areaFbo);
        m_timer.BeginFrame();

        UploadPending();
        EnsureTargets(width, height);

        glBindFramebuffer(GL_FRAMEBUFFER, m_msaaFbo);
        glViewport(0, 0, width, height);
        const Palette& palette = *frame.palette;
        glClearColor(frame.fogColor.x, frame.fogColor.y, frame.fogColor.z, 1);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);

        // Sky, behind everything.
        glDisable(GL_DEPTH_TEST);
        SetCommonUniforms(m_skyProgram, frame);
        const Mat4 inverse = Inverse(frame.viewProj);
        glUniformMatrix4fv(m_skyProgram.invViewProj, 1, GL_FALSE, inverse.m);
        glUniform3f(m_skyProgram.skyTop, frame.skyTop.x, frame.skyTop.y, frame.skyTop.z);
        glBindVertexArray(m_emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glCullFace(GL_BACK);
        glFrontFace(GL_CCW);

        // Floor (writes depth so text and shadows sit on it).
        const Vec3 sun = SunDirection();
        SetCommonUniforms(m_floorProgram, frame);
        glUniform3f(m_floorProgram.floorColor, palette.floor.x, palette.floor.y, palette.floor.z);
        glBindVertexArray(m_emptyVao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        // Blocks, then the landscape's.
        if (m_blocks.Count() > 0 || m_landBlocks.Count() > 0)
        {
            glEnable(GL_CULL_FACE);
            SetCommonUniforms(m_blockProgram, frame);
            glUniform3f(m_blockProgram.sunDir, sun.x, sun.y, sun.z);
            glUniform3f(m_blockProgram.skyDir, SkyDirection.x, SkyDirection.y, SkyDirection.z);
            glUniform3f(m_blockProgram.ground, palette.hemiGround.x, palette.hemiGround.y, palette.hemiGround.z);
            // Only the runs whose boxes the view (and the fog) leave visible.
            const Frustum frustum = FrustumFrom(frame.viewProj);
            uint32_t drawn = 0, total = 0;
            for (auto [blocks, ranges] : {std::pair{&m_blocks, &m_blockRanges}, std::pair{&m_landBlocks, &m_landRanges}})
            {
                const auto count = static_cast<uint32_t>(blocks->Count());
                total += count;
                for (const auto& [first, run] : VisibleRuns(*ranges, frustum, frame.eye, frame.fogEnd + CullSlack, count))
                {
                    blocks->BindFrom(first);
                    glDrawElementsInstanced(GL_TRIANGLES, m_meshIndexCount, GL_UNSIGNED_SHORT, nullptr, static_cast<GLsizei>(run));
                    drawn += run;
                }
            }
            m_timer.NoteBlocks(drawn, total);
            glDisable(GL_CULL_FACE);
        }

        // Everything below blends and leaves depth untouched. Destination alpha
        // stays 1 so GTK composites the area as opaque.
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);

        if (m_shadows.Count() > 0)
        {
            SetCommonUniforms(m_shadowProgram, frame);
            glUniform1f(m_shadowProgram.strength, palette.shadowStrength);
            m_shadows.Bind();
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_shadows.Count());
        }

        if (m_flows.Count() > 0)
        {
            SetCommonUniforms(m_flowProgram, frame);
            glUniform1f(m_flowProgram.time, frame.time);
            m_flows.Bind();
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_flows.Count());
        }

        const bool thumbs = m_thumbs.Count() > 0 && m_thumbAtlas.ready;
        const bool text = m_text.Count() > 0 && m_textAtlas.ready;
        const bool landText = m_landText.Count() > 0 && m_landAtlas.ready;
        if (thumbs || text || landText)
        {
            SetCommonUniforms(m_quadProgram, frame);
            glUniform1i(m_quadProgram.texture, 0);
            glActiveTexture(GL_TEXTURE0);
            // Mode 1 draws images, mode 0 tints text coverage.
            if (thumbs)
            {
                DrawQuads(m_thumbs, m_thumbAtlas.texture, 1);
            }
            if (text)
            {
                DrawQuads(m_text, m_textAtlas.texture, 0);
            }
            if (landText)
            {
                DrawQuads(m_landText, m_landAtlas.texture, 0);
            }
        }

        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);

        // Resolve the multisampled image into the GLArea's framebuffer.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(areaFbo));
        glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(areaFbo));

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
