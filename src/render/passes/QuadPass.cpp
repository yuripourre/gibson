#include "QuadPass.h"

#include "GlCommon.h"

#include <algorithm>
#include <numeric>

namespace Gibson
{
    void QuadPass::Realize(bool useEs)
    {
        m_program = Link(QuadShader, useEs);
        for (InstanceBuffer<QuadInstance>* quads : {&m_text, &m_thumbs, &m_landText, &m_landIcons})
        {
            quads->Realize(QuadAttributes);
        }
        for (InstanceBuffer<QuadInstance>& quads : m_previewQuads)
        {
            quads.Realize(QuadAttributes);
        }
        glBindVertexArray(0);
        // Atlases already uploaded went with the old context.
        glGenTextures(1, &m_textAtlas.texture);
        glGenTextures(1, &m_thumbAtlas.texture);
        glGenTextures(1, &m_landAtlas.texture);
        glGenTextures(1, &m_iconAtlas.texture);
        m_textAtlas.ready = m_thumbAtlas.ready = m_landAtlas.ready = m_iconAtlas.ready = false;
        for (AtlasTexture<ThumbImage>& image : m_previewImages)
        {
            glGenTextures(1, &image.texture);
            image.ready = false;
        }
        m_anisotropy = 0;
        if (!useEs ? epoxy_gl_version() >= 46 || epoxy_has_gl_extension("GL_ARB_texture_filter_anisotropic") ||
                         epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic")
                   : epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic"))
        {
            glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m_anisotropy);
            m_anisotropy = std::min(m_anisotropy, 8.0f);
        }
    }

    void QuadPass::Unrealize()
    {
        glDeleteProgram(m_program.id);
        for (InstanceBuffer<QuadInstance>* quads : {&m_text, &m_thumbs, &m_landText, &m_landIcons})
        {
            quads->Unrealize();
        }
        const GLuint textures[] = {m_textAtlas.texture, m_thumbAtlas.texture, m_landAtlas.texture, m_iconAtlas.texture};
        glDeleteTextures(4, textures);
        for (InstanceBuffer<QuadInstance>& quads : m_previewQuads)
        {
            quads.Unrealize();
        }
        for (AtlasTexture<ThumbImage>& image : m_previewImages)
        {
            glDeleteTextures(1, &image.texture);
        }
    }

    void QuadPass::SetPreviewQuad(int slot, std::optional<QuadInstance> quad)
    {
        std::vector<QuadInstance> quads;
        if (quad)
        {
            quads.push_back(*quad);
            m_previewCenters[slot] = {quad->center[0], quad->center[1], quad->center[2]};
        }
        m_previewQuads[slot].Set(std::move(quads));
    }

    void QuadPass::UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels)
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

    void QuadPass::Upload()
    {
        m_text.Upload();
        m_thumbs.Upload();
        m_landText.Upload();
        m_landIcons.Upload();
        for (AtlasTexture<TextImage>* atlas : {&m_landAtlas, &m_textAtlas})
        {
            if (atlas->pending)
            {
                UploadTexture(atlas->texture, GL_RED, atlas->pending->width, atlas->pending->height, atlas->pending->pixels.data());
                atlas->pending.reset();
                atlas->ready = true;
            }
        }
        std::vector<AtlasTexture<ThumbImage>*> images{&m_thumbAtlas, &m_iconAtlas};
        for (size_t i = 0; i < m_previewImages.size(); ++i)
        {
            m_previewQuads[i].Upload();
            images.push_back(&m_previewImages[i]);
        }
        for (AtlasTexture<ThumbImage>* atlas : images)
        {
            if (atlas->pending)
            {
                UploadTexture(atlas->texture, GL_RGBA, atlas->pending->width, atlas->pending->height, atlas->pending->rgba.data());
                atlas->pending.reset();
                atlas->ready = true;
            }
        }
    }

    void QuadPass::DrawQuads(InstanceBuffer<QuadInstance>& quads, GLuint texture, int mode)
    {
        glUniform1i(m_program.mode, mode);
        glBindTexture(GL_TEXTURE_2D, texture);
        quads.Bind();
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, quads.Count());
    }

    void QuadPass::Draw(const FrameParams& frame)
    {
        const bool thumbs = m_thumbs.Count() > 0 && m_thumbAtlas.ready;
        const bool text = m_text.Count() > 0 && m_textAtlas.ready;
        const bool landText = m_landText.Count() > 0 && m_landAtlas.ready;
        const bool icons = m_landIcons.Count() > 0 && m_iconAtlas.ready;
        bool previews = false;
        for (size_t i = 0; i < m_previewQuads.size(); ++i)
        {
            previews = previews || (m_previewQuads[i].Count() > 0 && m_previewImages[i].ready);
        }
        if (!thumbs && !text && !landText && !icons && !previews)
        {
            return;
        }
        SetCommonUniforms(m_program, frame);
        glUniform1i(m_program.texture, 0);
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
        if (icons)
        {
            DrawQuads(m_landIcons, m_iconAtlas.texture, 1);
        }
        // Blended quads write no depth, so the far ones must go down first.
        std::array<size_t, MaxPreviews> order;
        std::iota(order.begin(), order.end(), size_t{0});
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return Length(m_previewCenters[a] - frame.eye) > Length(m_previewCenters[b] - frame.eye);
        });
        for (const size_t i : order)
        {
            if (m_previewQuads[i].Count() > 0 && m_previewImages[i].ready)
            {
                DrawQuads(m_previewQuads[i], m_previewImages[i].texture, 1);
            }
        }
    }
}
