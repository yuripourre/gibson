#pragma once

#include "GlBatch.h"
#include "RenderPass.h"
#include "Shaders.h"
#include "TextAtlas.h"
#include "Thumbs.h"

#include <memory>
#include <vector>

namespace Gibson
{
    // Textured quads: thumbnails on top of blocks, then the folder's text,
    // then the landscape's text and app icons, each from its own atlas.
    class QuadPass : public RenderPass
    {
    public:
        void SetText(std::vector<QuadInstance> quads) { m_text.Set(std::move(quads)); }
        void SetThumbs(std::vector<QuadInstance> quads) { m_thumbs.Set(std::move(quads)); }
        void SetLandText(std::vector<QuadInstance> quads) { m_landText.Set(std::move(quads)); }
        void SetTextAtlas(std::shared_ptr<TextImage> image) { m_textAtlas.pending = std::move(image); }
        void SetThumbAtlas(std::shared_ptr<ThumbImage> image) { m_thumbAtlas.pending = std::move(image); }
        void SetLandIcons(std::vector<QuadInstance> quads) { m_landIcons.Set(std::move(quads)); }
        void SetLandIconAtlas(std::shared_ptr<ThumbImage> image) { m_iconAtlas.pending = std::move(image); }
        void SetLandAtlas(std::shared_ptr<TextImage> image) { m_landAtlas.pending = std::move(image); }

        void Realize(bool useEs) override;
        void Unrealize() override;
        void Upload() override;
        void Draw(const FrameParams& frame) override;

    private:
        void UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels);
        void DrawQuads(InstanceBuffer<QuadInstance>& quads, GLuint texture, int mode);

        GlProgram m_program;
        InstanceBuffer<QuadInstance> m_text;
        InstanceBuffer<QuadInstance> m_thumbs;
        InstanceBuffer<QuadInstance> m_landText;
        InstanceBuffer<QuadInstance> m_landIcons;
        AtlasTexture<TextImage> m_textAtlas;
        AtlasTexture<ThumbImage> m_thumbAtlas;
        AtlasTexture<ThumbImage> m_iconAtlas;
        AtlasTexture<TextImage> m_landAtlas;
        float m_anisotropy{};
    };
}
