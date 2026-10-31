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
        mesh.vertices.push_back({});
        mesh.indices.push_back(0);
        const auto encoded = EncodeMesh(mesh);
        const auto decoded = DecodeMesh(encoded);
        ASSERT_TRUE(decoded);
        EXPECT_TRUE(decoded->colored);
        EXPECT_FLOAT_EQ(decoded->size.y, 2);
    }

    TEST(Meshes, IsModelFileByExtension)
    {
        EXPECT_TRUE(IsModelFile("ship.glb"));
        EXPECT_TRUE(IsModelFile("Part.STL"));
        EXPECT_FALSE(IsModelFile("notes.txt"));
    }
}
