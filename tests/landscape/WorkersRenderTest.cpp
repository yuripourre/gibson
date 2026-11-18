// The worker figures through the whole renderer, against a real OpenGL ES
// context (HeadlessGl): the path that crashed when the landscape first drew
// models. Batches change every frame (a hovered figure pops out of its hat, a
// job starts and ends), and the ones far away are culled, so draws start past
// the first instance of a batch.

#include "GlRenderer.h"
#include "HeadlessGl.h"
#include "Theme.h"
#include "parts/PeersPart.h"
#include "parts/WorkersBuilder.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        using TestSupport::HeadlessGl;

        constexpr Vec3 Fog{0.9f, 0.9f, 0.95f};
        constexpr float CameraLift = 1.0f;
        constexpr float CameraDistance = 2.2f;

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

        const LandBox* WorkerBox(const LandGeometry& out, const std::string& uri)
        {
            const auto found = std::find_if(out.boxes.begin(), out.boxes.end(), [&](const LandBox& box) { return box.pick.uri == uri; });
            return found == out.boxes.end() ? nullptr : &*found;
        }

        // On this computer's worker. The islands across the river are past the fog, so they are culled.
        FrameParams Frame(Vec3 focus, float time)
        {
            const Vec3 eye{focus.x, focus.y + CameraLift, focus.z + CameraDistance};
            const float aspect = static_cast<float>(HeadlessGl::Width) / HeadlessGl::Height;
            const Mat4 viewProj = Perspective(0.9f, aspect, 0.1f, 100) * LookAt(eye, focus, {0, 1, 0});
            return {viewProj, eye, &PaletteFor(false), 4, 8, Fog, Fog, time, focus};
        }

        Vec3 WorkerFocus(const LandGeometry& out)
        {
            // This computer's first figure: its job, or else its free slot.
            const LandBox* run = WorkerBox(out, MakeWorkerUri("a", "run", "job1"));
            run = run ? run : WorkerBox(out, MakeWorkerUri("a", "run", "free1"));
            EXPECT_NE(run, nullptr);
            if (run == nullptr)
            {
                return {};
            }
            return {(run->min.x + run->max.x) / 2, (run->min.y + run->max.y) / 2, (run->min.z + run->max.z) / 2};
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
        // Two at a time: a job and a free slot, or two free slots.
        self.gen.limit = 2;
        PeerView other = Computer("b", "Hunyuan", false, {{"tm", true, "", ""}, {"run", true, "", ""}});
        PeersPart part;
        const std::vector<std::string> hovers{MakeWorkerUri("a", "run", "free1"), MakeWorkerUri("a", "run", "free2"), "", MakeWorkerUri("a", "run", "free1"), ""};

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
            Draw(gl, renderer, out, Frame(WorkerFocus(out), now));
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
        const FrameParams frame = Frame(WorkerFocus(with), 10);
        Draw(gl, renderer, with, frame);
        const auto figure = gl.Pixel(x, y);
        LandGeometry without = with;
        without.models.clear();
        Draw(gl, renderer, without, frame);
        EXPECT_NE(gl.Pixel(x, y), figure);
        EXPECT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR));
        renderer.Unrealize();
    }
}
