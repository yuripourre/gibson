// ModelPass against a real OpenGL ES context (HeadlessGl): what unit tests of
// the data alone cannot see, such as a vertex array built from freed memory.

#include "HeadlessGl.h"
#include "Theme.h"
#include "passes/ModelPass.h"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>

namespace Gibson
{
    namespace
    {
        using TestSupport::HeadlessGl;

        constexpr Vec3 Sky{0.0f, 0.0f, 1.0f};

        // A unit cube standing on y=0, one color, a normal per face.
        std::shared_ptr<const ModelMesh> Cube(Vec3 color)
        {
            auto mesh = std::make_shared<ModelMesh>();
            const Vec3 normals[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
            for (const Vec3& n : normals)
            {
                // Two axes across the face, chosen so the corners wind counter-clockwise from outside.
                const Vec3 u = std::fabs(n.y) > 0 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
                const Vec3 v = Cross(n, u);
                const uint32_t first = static_cast<uint32_t>(mesh->vertices.size());
                for (const auto& [a, b] : {std::pair{-1.0f, -1.0f}, std::pair{1.0f, -1.0f}, std::pair{1.0f, 1.0f}, std::pair{-1.0f, 1.0f}})
                {
                    const Vec3 p = (n + u * a + v * b) * 0.5f + Vec3{0, 0.5f, 0};
                    mesh->vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}, {color.x, color.y, color.z}});
                }
                mesh->indices.insert(mesh->indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            mesh->size = {1, 1, 1};
            mesh->colored = true;
            return mesh;
        }

        ModelInstance At(float x, float z)
        {
            return {{x, 0, z}, 1, {1, 1, 1}, 0};
        }

        FrameParams Frame()
        {
            const Vec3 eye{0, 2, 5};
            const float aspect = static_cast<float>(HeadlessGl::Width) / HeadlessGl::Height;
            return {Perspective(1.0f, aspect, 0.1f, 200), eye, &PaletteFor(false), 100, 150, Sky, Sky, 0, {0, 0, 0}};
        }

        FrameParams Looking()
        {
            FrameParams frame = Frame();
            frame.viewProj = frame.viewProj * LookAt(frame.eye, {0, 0.5f, 0}, {0, 1, 0});
            return frame;
        }

        // Whether the pixel at the middle of the frame is the cube, not the sky.
        bool CubeInTheMiddle(const HeadlessGl& gl)
        {
            const auto pixel = gl.Pixel(HeadlessGl::Width / 2, HeadlessGl::Height / 2);
            return pixel[2] < 128 && pixel[0] > 64;
        }

        void DrawFrame(const HeadlessGl& gl, ModelPass& pass)
        {
            gl.Clear(Sky.x, Sky.y, Sky.z);
            pass.Upload();
            pass.Draw(Looking());
        }
    }

    TEST(ModelPassGl, DrawsAModelWhoseFirstInstanceIsOutOfView)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        ModelPass pass;
        pass.Realize(true);
        // The first instance is far out of view, so the draw starts at the second (BindFrom(1)).
        pass.SetBatches({{Cube({1, 0, 0}), {At(-1000, 0), At(0, 0)}}});
        DrawFrame(gl, pass);
        EXPECT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR));
        EXPECT_TRUE(CubeInTheMiddle(gl));
        pass.Unrealize();
    }

    // The landscape hands over new batches on every rebuild (many a second
    // while a worker figure moves): meshes come and go, the ones that stay
    // move inside the pass, and their draws often start past the first
    // instance. Each frame must still draw, and never from freed memory (the
    // sanitizer build, `make test-asan`, catches that at once).
    TEST(ModelPassGl, KeepsDrawingWhileItsBatchesChangeEveryFrame)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        const auto red = Cube({1, 0, 0});
        const auto other = Cube({0, 1, 0});
        const auto third = Cube({1, 1, 0});
        ModelPass pass;
        pass.Realize(true);
        for (int frame = 0; frame < 30; ++frame)
        {
            std::vector<ModelDrawBatch> batches;
            // Meshes before it come and go, so the red cube's place in the pass changes.
            if (frame % 2 == 0)
            {
                batches.push_back({other, {At(1000, 0)}});
            }
            if (frame % 3 == 0)
            {
                batches.push_back({third, {At(-1000, 5)}});
            }
            std::vector<ModelInstance> instances{At(-1000, 0)};
            for (int extra = 0; extra < frame % 4; ++extra)
            {
                instances.push_back(At(1000, static_cast<float>(extra)));
            }
            instances.push_back(At(0, 0));
            batches.push_back({red, instances});
            pass.SetBatches(std::move(batches));
            DrawFrame(gl, pass);
            ASSERT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR)) << "frame " << frame;
            ASSERT_TRUE(CubeInTheMiddle(gl)) << "frame " << frame;
        }
        pass.Unrealize();
    }

    TEST(ModelPassGl, AMeshThatLeavesIsGoneFromTheNextFrame)
    {
        HeadlessGl gl;
        if (!gl.Ready())
        {
            GTEST_SKIP() << gl.Why();
        }
        ModelPass pass;
        pass.Realize(true);
        pass.SetBatches({{Cube({1, 0, 0}), {At(0, 0)}}});
        DrawFrame(gl, pass);
        EXPECT_TRUE(CubeInTheMiddle(gl));
        // Set while no frame is being drawn: the old mesh's buffers wait for the next upload.
        pass.SetBatches({});
        DrawFrame(gl, pass);
        EXPECT_EQ(gl.Error(), static_cast<GLenum>(GL_NO_ERROR));
        EXPECT_FALSE(CubeInTheMiddle(gl));
        pass.Unrealize();
    }
}
