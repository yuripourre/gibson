#include "Geometry.h"

#include "VecMath.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(RoundedBox, HasWallsAndATopCap)
    {
        const Mesh mesh = RoundedBox(0.16f, 5);
        // 4 corners of 6 points: 2 wall vertices each, plus the cap's center and rim.
        constexpr size_t outline = 4 * 6;
        EXPECT_EQ(mesh.vertices.size(), outline * 2 + 1 + outline);
        EXPECT_EQ(mesh.indices.size(), outline * 6 + outline * 3);
    }

    TEST(RoundedBox, StaysInTheUnitBlock)
    {
        for (const MeshVertex& v : RoundedBox().vertices)
        {
            EXPECT_GE(v.position[0], -0.5f - 1e-5f);
            EXPECT_LE(v.position[0], 0.5f + 1e-5f);
            EXPECT_GE(v.position[1], 0);
            EXPECT_LE(v.position[1], 1);
            EXPECT_GE(v.position[2], -0.5f - 1e-5f);
            EXPECT_LE(v.position[2], 0.5f + 1e-5f);
        }
    }

    TEST(RoundedBox, NormalsAreUnitLength)
    {
        for (const MeshVertex& v : RoundedBox().vertices)
        {
            EXPECT_NEAR(Length({v.normal[0], v.normal[1], v.normal[2]}), 1, 1e-5f);
        }
    }

    TEST(RoundedBox, IndicesAreInRange)
    {
        const Mesh mesh = RoundedBox();
        for (uint16_t index : mesh.indices)
        {
            EXPECT_LT(index, mesh.vertices.size());
        }
    }

    TEST(RoundedBox, FacesPointOutward)
    {
        const Mesh mesh = RoundedBox();
        for (size_t i = 0; i < mesh.indices.size(); i += 3)
        {
            const auto p = [&](size_t k) {
                const float* v = mesh.vertices[mesh.indices[i + k]].position;
                return Vec3{v[0], v[1], v[2]};
            };
            const Vec3 a = p(0), b = p(1), c = p(2);
            const Vec3 normal = Cross(b - a, c - a);
            // Counter-clockwise from outside: the face normal points away from the block's middle.
            const Vec3 center = (a + b + c) * (1.0f / 3);
            EXPECT_GE(Dot(normal, center - Vec3{0, 0.5f, 0}), -1e-6f) << "triangle " << i / 3;
        }
    }
}
