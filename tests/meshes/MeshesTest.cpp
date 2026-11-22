#include "MeshCache.h"
#include "MeshFit.h"
#include "MeshLimits.h"
#include "IsModelFile.h"
#include "StlParser.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace Gibson
{
    TEST(Meshes, StlAsciiParses)
    {
        const std::string text = R"(solid test
  facet normal 0 0 1
    outer loop
      vertex 0 0 0
      vertex 1 0 0
      vertex 0 1 0
    endloop
  endfacet
endsolid test
)";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseStl(data, false);
        ASSERT_TRUE(mesh);
        EXPECT_EQ(mesh->indices.size(), 3u);
        EXPECT_NEAR(mesh->vertices[0].position[1], 0, 1e-3f);
    }

    TEST(Meshes, FitScalesToFootprint)
    {
        ModelMesh mesh;
        for (int i = 0; i < 3; ++i)
        {
            ModelVertex v{};
            v.position[0] = static_cast<float>(i * 10);
            mesh.vertices.push_back(v);
        }
        mesh.indices = {0, 1, 2};
        FitModelMesh(mesh);
        EXPECT_LE(mesh.size.x, ModelFootprint + 0.01f);
    }

    TEST(Meshes, CacheRoundTrip)
    {
        ModelMesh mesh;
        mesh.colored = true;
        mesh.size = {1, 2, 1};
        mesh.vertices.resize(3);
        mesh.indices = {0, 1, 2};
        const auto encoded = EncodeMesh(mesh);
        const auto decoded = DecodeMesh(encoded);
        ASSERT_TRUE(decoded);
        EXPECT_TRUE(decoded->colored);
        EXPECT_FLOAT_EQ(decoded->size.y, 2);
    }

    TEST(Meshes, CacheRefusesAMeshThatIsNotWhatItClaims)
    {
        ModelMesh mesh;
        mesh.size = {1, 1, 1};
        mesh.vertices.resize(3);
        mesh.indices = {0, 1, 2};
        const std::vector<uint8_t> good = EncodeMesh(mesh);
        ASSERT_TRUE(DecodeMesh(good));
        // The counts sit after magic, version, colored and size: 4 + 4 + 1 + 12 bytes.
        constexpr size_t Counts = 21;
        const auto withU32 = [&](size_t at, uint32_t value) {
            std::vector<uint8_t> bad = good;
            for (int b = 0; b < 4; ++b)
            {
                bad[at + b] = static_cast<uint8_t>(value >> (8 * b));
            }
            return bad;
        };
        // More vertices or indices than the bytes hold, and no huge allocation for them.
        EXPECT_FALSE(DecodeMesh(withU32(Counts, 0xFFFFFFFFu)));
        EXPECT_FALSE(DecodeMesh(withU32(Counts + 4, 0xFFFFFFF0u)));
        // An index past the vertices.
        EXPECT_FALSE(DecodeMesh(withU32(good.size() - 4, 3)));
        // Not whole triangles.
        mesh.indices = {0, 1};
        EXPECT_FALSE(DecodeMesh(EncodeMesh(mesh)));
        // Too many triangles.
        mesh.indices.assign((MaxModelTriangles + 1) * 3, 0);
        EXPECT_FALSE(DecodeMesh(EncodeMesh(mesh)));
        // A size that is not a number.
        mesh.indices = {0, 1, 2};
        mesh.size.y = std::nanf("");
        EXPECT_FALSE(DecodeMesh(EncodeMesh(mesh)));
        // Bytes left over.
        std::vector<uint8_t> longer = good;
        longer.push_back(0);
        EXPECT_FALSE(DecodeMesh(longer));
    }

    TEST(Meshes, IsModelFileByExtension)
    {
        EXPECT_TRUE(IsModelFile("ship.glb"));
        EXPECT_TRUE(IsModelFile("Part.STL"));
        EXPECT_FALSE(IsModelFile("notes.txt"));
    }
}
