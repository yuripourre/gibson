// The worker figures through the whole renderer, against a real OpenGL ES
// context (HeadlessGl): the path that crashed when the landscape first drew
// models. Batches change every frame (a hovered figure pops out of its hat, a
// job starts and ends), and the ones far away are culled, so draws start past
// the first instance of a batch.

#include "GlRenderer.h"
#include "HeadlessGl.h"
#include "Station.h"
#include "Theme.h"
#include "parts/PeersPart.h"
#include "parts/WorkersBuilder.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        using TestSupport::HeadlessGl;

        constexpr Vec3 Fog{0.9f, 0.9f, 0.95f};

        PeerView Computer(const std::string& fingerprint, const std::string& name, bool self, std::vector<PeerWorker> workers)
        {
            PeerView peer;
            peer.fingerprint = fingerprint;
            peer.name = name;
            peer.state = PeerState::Online;
            peer.paired = true;
            peer.self = self;
            peer.workers = std::move(workers);
            return peer;
        }

        // Close in front of this computer's pad, on its middle worker; the
        // islands across the river are past the fog, so they are culled.
        FrameParams Frame(const District& district, float time)
        {
            const Vec3 center = LocalStationCenter(district);
            const float row = StationFrontEdge(center, LocalScale().padDepth) + 0.75f;
            const Vec3 eye{center.x, 1.0f, row + 2.0f};
            const Vec3 focus{center.x, 0.15f, row};
            const float aspect = static_cast<float>(HeadlessGl::Width) / HeadlessGl::Height;
            const Mat4 viewProj = Perspective(0.9f, aspect, 0.1f, 100) * LookAt(eye, focus, {0, 1, 0});
            return {viewProj, eye, &PaletteFor(false), 4, 8, Fog, Fog, time, focus};
        }

        void Draw(const HeadlessGl& gl, GlRenderer& renderer, const LandGeometry& out, const FrameParams& frame)
        {
            renderer.SetLandBlocks(out.blocks, out.blockRanges);
            renderer.SetLandModels(out.models);
            renderer.SetLandShadows(out.shadows);
            gl.Bind();
            renderer.Render(frame, HeadlessGl::Width, HeadlessGl::Height);
        }
    }

    TEST(WorkersRender, FiguresDrawWhileTheyPopUpWorkAndGetCulled)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        GlRenderer renderer;
        renderer.Realize(true, false);

        LandContext context;
        context.district = {0, -10, 20};
        context.hasArea = true;
        const std::vector<PeerWorker> mine{{"tm", true, "", ""}, {"run", true, "", ""}, {"moddern", false, "no model", ""}};
        PeerView self = Computer("a", "Me", true, mine);
        PeerView other = Computer("b", "Hunyuan", false, {{"tm", true, "", ""}, {"run", true, "", ""}});
        PeersPart part;
        const std::vector<std::string> hovers{MakeWorkerUri("a", "run"), MakeWorkerUri("a", "tm"), "", MakeWorkerUri("a", "moddern"), ""};

        for (int frame = 0; frame < 60; ++frame)
        {
            const float now = static_cast<float>(frame) * 0.05f;
            // Jobs start and end here and there: bodies and boots come and go from the batches.
            other.gen.running = frame % 20 >= 10;
            other.gen.worker = "run";
            other.gen.progress = 0.5f;
            self.gen.running = frame % 14 >= 7;
            self.gen.worker = "tm";
            part.Set({self, other});
            part.SetHoveredWorker(hovers[static_cast<size_t>(frame / 6) % hovers.size()], now);
            context.now = now;
            LandGeometry out;
            part.Build(context, out);
            Draw(gl, renderer, out, Frame(context.district, now));
            ASSERT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR)) << "frame " << frame;
        }

        // And something was drawn where the middle figure stands.
        const int x = HeadlessGl::Width / 2;
        const int y = HeadlessGl::Height / 2;
        self.gen.running = true;
        self.gen.worker = "run";
        part.Set({self, other});
        LandGeometry with;
        part.Build(context, with);
        Draw(gl, renderer, with, Frame(context.district, 10));
        const auto figure = gl.Pixel(x, y);
        LandGeometry without = with;
        without.models.clear();
        Draw(gl, renderer, without, Frame(context.district, 10));
        EXPECT_NE(gl.Pixel(x, y), figure);
        EXPECT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR));
        renderer.Unrealize();
    }
}
