#pragma once

#include "TextAtlas.h"
#include "Theme.h"
#include "Thumbs.h"
#include "math.h"

#include <epoxy/gl.h>

#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    // Toward the sun: front-left and high, so blocks face the light and their
    // shadows fall behind them rather than over the names in front.
    inline Vec3 SunDirection()
    {
        return Normalize({-0.4f, 1.0f, 0.35f});
    }

    // One rounded block (or folder page), drawn as an instance of the unit box.
    struct BlockInstance
    {
        float position[3];
        float scale[3];
        float color[3];
    };

    // A soft rounded-rectangle shadow lying on the floor under a block.
    struct ShadowInstance
    {
        float center[2];
        float halfSize[2];
        float radius;
        float opacity;
        float blur;
    };

    // A textured quad: center ± axisU spans the texture's width, center ± axisV
    // its height (+axisV is the top edge).
    struct QuadInstance
    {
        float center[3];
        float axisU[3];
        float axisV[3];
        float uv[4];
        float color[4];
    };

    // A strip lying on the floor from `segment` (x0, z0) to (x1, z1).
    enum class FlowKind
    {
        // Ripples drifting along at `speed` units/s.
        Water,
        // A steady line.
        Trace,
        // A bright blob running the length once, from time `phase` for `speed` seconds.
        Pulse,
        // A dashed line.
        Dashes,
    };

    struct FlowInstance
    {
        float segment[4];
        // width, kind, speed (or duration), phase
        float params[4];
        float color[4];
    };

    struct FrameParams
    {
        Mat4 viewProj;
        Vec3 eye;
        const Palette* palette;
        float fogStart;
        float fogEnd;
        // The sky: the horizon color is also what the scene fades into.
        Vec3 fogColor;
        Vec3 skyTop;
        // Seconds, for flowing water and pulses.
        float time;
    };

    // All GL work. Setters only stage data; uploads happen inside Render(), where
    // GtkGLArea has made the context current.
    class GlRenderer
    {
    public:
        // `useEs` picks GLSL ES 3.00 instead of GLSL 3.30.
        void Realize(bool useEs, bool profile);
        void Unrealize();

        void SetBlocks(std::vector<BlockInstance> blocks);
        // Replaces one instance; only the touched range is re-uploaded.
        void UpdateBlock(int index, const BlockInstance& block);
        void SetShadows(std::vector<ShadowInstance> shadows);
        void SetText(std::vector<QuadInstance> quads);
        void SetThumbs(std::vector<QuadInstance> quads);
        void SetTextAtlas(std::shared_ptr<TextImage> image);
        void SetThumbAtlas(std::shared_ptr<ThumbImage> image);

        // The live landscape: its own blocks, floor strips and labels, replaced wholesale.
        void SetLandBlocks(std::vector<BlockInstance> blocks);
        void SetFlows(std::vector<FlowInstance> flows);
        void SetLandText(std::vector<QuadInstance> quads);
        // Standing signs in the land atlas, laid out for the current view.
        void SetLandSigns(std::vector<QuadInstance> quads);
        void SetLandAtlas(std::shared_ptr<TextImage> image);

        // Draws into the currently bound framebuffer (the GLArea's), `width` x
        // `height` device pixels.
        void Render(const FrameParams& frame, int width, int height);

        // Saves the frame just presented (read back from the GLArea's own
        // framebuffer) as a PNG. Call right after Render().
        void Capture(const std::string& path, int width, int height);

    private:
        struct Program
        {
            GLuint id{};
            GLint viewProj{-1}, eye{-1}, sunDir{-1}, skyDir{-1}, ground{-1}, fogColor{-1}, fog{-1};
            GLint floorColor{-1}, strength{-1}, mode{-1}, texture{-1};
            GLint invViewProj{-1}, skyTop{-1}, time{-1};
        };

        GLuint Compile(const char* vertex, const char* fragment);
        Program MakeProgram(const char* vertex, const char* fragment);
        void SetCommonUniforms(const Program& program, const FrameParams& frame);
        void UploadPending();
        void EnsureTargets(int width, int height);
        void UploadTexture(GLuint texture, GLenum format, int width, int height, const void* pixels);
        void ReadTimer();

        bool m_useEs{};
        bool m_profile{};
        bool m_realized{};

        Program m_blockProgram, m_floorProgram, m_shadowProgram, m_quadProgram, m_skyProgram, m_flowProgram;
        GLuint m_emptyVao{};
        GLuint m_blockVao{}, m_meshVbo{}, m_meshIbo{}, m_blockVbo{};
        GLsizei m_meshIndexCount{};
        GLuint m_shadowVao{}, m_shadowVbo{};
        GLuint m_textVao{}, m_textVbo{};
        GLuint m_thumbVao{}, m_thumbVbo{};
        GLuint m_textTexture{}, m_thumbTexture{};
        GLuint m_landVao{}, m_landVbo{};
        GLuint m_flowVao{}, m_flowVbo{};
        GLuint m_landTextVao{}, m_landTextVbo{}, m_landTextTexture{};
        GLuint m_landSignVao{}, m_landSignVbo{};
        GLuint m_msaaFbo{}, m_msaaColor{}, m_msaaDepth{};
        int m_targetWidth{}, m_targetHeight{};
        float m_anisotropy{};

        std::vector<BlockInstance> m_blocks;
        std::vector<ShadowInstance> m_shadows;
        std::vector<QuadInstance> m_text;
        std::vector<QuadInstance> m_thumbs;
        std::shared_ptr<TextImage> m_textImage;
        std::shared_ptr<ThumbImage> m_thumbImage;
        std::vector<BlockInstance> m_landBlocks;
        std::vector<FlowInstance> m_flows;
        std::vector<QuadInstance> m_landText;
        std::vector<QuadInstance> m_landSigns;
        std::shared_ptr<TextImage> m_landImage;
        bool m_landDirty{}, m_flowsDirty{}, m_landTextDirty{}, m_landSignsDirty{}, m_hasLandText{};
        GLsizei m_landCount{}, m_flowCount{}, m_landTextCount{}, m_landSignCount{};
        bool m_blocksDirty{}, m_shadowsDirty{}, m_textDirty{}, m_thumbsDirty{};
        int m_blockDirtyFirst{-1}, m_blockDirtyLast{-1};
        bool m_hasText{}, m_hasThumbs{};
        GLsizei m_blockCapacity{}, m_blockCount{}, m_shadowCount{}, m_textCount{}, m_thumbCount{};

        // Development profiling (desktop GL only).
        GLuint m_timer{};
        bool m_timerPending{};
        double m_gpuMsTotal{};
        int m_gpuSamples{};
        int m_frames{};
        gint64 m_framesSince{};
    };
}
