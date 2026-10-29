#include "QuadPass.h"

#include "GlCommon.h"

#include <algorithm>

namespace Gibson
{
    void QuadPass::Realize(bool useEs)
    {
        m_program = Link(QuadShader, useEs);
        for (InstanceBuffer<QuadInstance>* quads : {&m_text, &m_thumbs, &m_landText, &m_landIcons})
        {
            quads->Realize(QuadAttributes);
        }
        glBindVertexArray(0);
        // Atlases already uploaded went with the old context.
        glGenTextures(1, &m_textAtlas.texture);
        glGenTextures(1, &m_thumbAtlas.texture);
        glGenTextures(1, &m_landAtlas.texture);
        glGenTextures(1, &m_iconAtlas.texture);
        m_textAtlas.ready = m_thumbAtlas.ready = m_landAtlas.ready = m_iconAtlas.ready = false;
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
        for (AtlasTexture<ThumbImage>* atlas : {&m_thumbAtlas, &m_iconAtlas})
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
        if (!thumbs && !text && !landText && !icons)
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
    }
}
