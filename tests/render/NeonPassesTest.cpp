// The circuit board's pieces against a real OpenGL ES context (HeadlessGl):
// every shader still links under GLSL ES, and packets ride pulses.

#include "HeadlessGl.h"
#include "Shaders.h"
#include "Theme.h"
#include "passes/PacketPass.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace Gibson
{
    namespace
    {
        using TestSupport::HeadlessGl;

        constexpr Vec3 Sky{0.0f, 0.0f, 0.0f};
        // The pulse below is halfway along at this time.
        constexpr float Halfway = 10.5f;

        FrameParams Frame(bool dark, float time)
        {
            const Vec3 eye{0, 1.2f, 2.5f};
            const float aspect = static_cast<float>(HeadlessGl::Width) / HeadlessGl::Height;
            FrameParams frame{Perspective(1.0f, aspect, 0.1f, 200), eye, &PaletteFor(dark), 100, 150, Sky, Sky, time, {0, 0, 0}};
            frame.viewProj = frame.viewProj * LookAt(eye, {0, 0.2f, 0}, {0, 1, 0});
            return frame;
        }

        // From x=-1 to x=1, starting at time 10 for one second.
        FlowInstance Pulse()
        {
            return {{-1, 0, 1, 0}, {0.1f, static_cast<float>(FlowKind::Pulse), 1, 10}, {0.2f, 0.9f, 1, 1}};
        }

        size_t LitPixels()
        {
            std::vector<uint8_t> rgba(static_cast<size_t>(HeadlessGl::Width) * HeadlessGl::Height * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, HeadlessGl::Width, HeadlessGl::Height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            size_t lit = 0;
            for (size_t i = 0; i < rgba.size(); i += 4)
            {
                lit += rgba[i] + rgba[i + 1] + rgba[i + 2] > 60 ? 1 : 0;
            }
            return lit;
        }

        size_t DrawPackets(const HeadlessGl& gl, PacketPass& pass, const FrameParams& frame)
        {
            gl.Clear(Sky.x, Sky.y, Sky.z);
            glEnable(GL_BLEND);
            glEnable(GL_DEPTH_TEST);
            pass.Upload();
            pass.Draw(frame);
            glDisable(GL_BLEND);
            return LitPixels();
        }
    }

    TEST(NeonGl, EveryShaderLinksUnderGlslEs)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        for (const ShaderSource* source : {&BlockShader, &FloorShader, &ShadowShader, &GlowShader, &QuadShader, &SkyShader, &FlowShader, &ModelShader,
                 &PacketShader})
        {
            const GlProgram program = Link(*source, true);
            GLint linked = 0;
            glGetProgramiv(program.id, GL_LINK_STATUS, &linked);
            EXPECT_EQ(linked, GL_TRUE);
            glDeleteProgram(program.id);
        }
        // The neon uniforms are where the theme sets them.
        const GlProgram block = Link(BlockShader, true);
        EXPECT_GE(block.rimLight, 0);
        glDeleteProgram(block.id);
        const GlProgram floor = Link(FloorShader, true);
        EXPECT_GE(floor.floorPattern, 0);
        glDeleteProgram(floor.id);
    }

    TEST(NeonGl, APacketRidesAPulseInBothThemes)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        PacketPass pass;
        pass.Realize(true);
        // A trace is not a pulse: it carries nothing.
        FlowInstance trace = Pulse();
        trace.params[1] = static_cast<float>(FlowKind::Trace);
        pass.SetFlows({trace, Pulse()});
        EXPECT_GT(DrawPackets(gl, pass, Frame(true, Halfway)), 0u);
        EXPECT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR));
        // Before it sets off and after it arrives, there is nothing to see.
        EXPECT_EQ(DrawPackets(gl, pass, Frame(true, 9)), 0u);
        EXPECT_EQ(DrawPackets(gl, pass, Frame(true, 12)), 0u);
        EXPECT_GT(DrawPackets(gl, pass, Frame(false, Halfway)), 0u);
        pass.SetFlows({trace});
        EXPECT_EQ(DrawPackets(gl, pass, Frame(true, Halfway)), 0u);
        pass.Unrealize();
    }
}
