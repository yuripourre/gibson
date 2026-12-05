#include "GltfParser.h"
#include "MeshCache.h"
#include "MeshFit.h"
#include "MeshLimits.h"
#include "MeshSimplify.h"
#include "IsModelFile.h"
#include "StlParser.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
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

    TEST(Meshes, GltfBakesItsBaseColorTextureIntoTheVertices)
    {
        // Two triangles over a 2x1 picture, red then blue: the first's corners
        // all sit on the red texel, the second's on the blue one. The material
        // halves the green and blue in linear light, as baseColorFactor
        // multiplies the texture: 0.735 of them as the screen shows it.
        const std::string text = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"byteLength": 120, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAQAAAAAAAAAAAAABAQAAAAAAAAAAAAAAAQAAAgD8AAAAAAACAPgAAAD8AAIA+AAAAPwAAgD4AAAA/AABAPwAAAD8AAEA/AAAAPwAAQD8AAAA/"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 72}, {"buffer": 0, "byteOffset": 72, "byteLength": 48}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 6, "type": "VEC3", "min": [0, 0, 0], "max": [3, 1, 0]},
    {"bufferView": 1, "componentType": 5126, "count": 6, "type": "VEC2"}],
  "images": [{"uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAIAAAB7QOjdAAAAD0lEQVR4nGP4z8DAwPAfAAcAAf9+CLHQAAAAAElFTkSuQmCC"}],
  "samplers": [{"wrapS": 33071, "wrapT": 33071}],
  "textures": [{"source": 0, "sampler": 0}],
  "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "baseColorFactor": [1, 0.5, 0.5, 1]}}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "material": 0}]}],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseGltf(data, "test.gltf", {});
        ASSERT_TRUE(mesh);
        ASSERT_EQ(mesh->vertices.size(), 6u);
        for (size_t i = 0; i < 6; ++i)
        {
            const float* color = mesh->vertices[i].color;
            const bool red = i < 3;
            EXPECT_NEAR(color[0], red ? 1.0f : 0.0f, 1e-3f) << i;
            EXPECT_NEAR(color[1], 0.0f, 1e-3f) << i;
            EXPECT_NEAR(color[2], red ? 0.0f : 0.7354f, 1e-3f) << i;
        }
    }

    TEST(Meshes, GltfSplitsAFaceSoTheMiddleOfThePictureSurvives)
    {
        // One triangle whose corners sit on the red ends of an 8-wide picture
        // and whose middle crosses the blue. Corner sampling alone would stay
        // red; the face has to be split for a blue vertex to appear.
        const std::string text = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"byteLength": 60, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAzcxMPQAAAD8zM3M/AAAAP83MTD0AAAA/"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 24}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC2"}],
  "images": [{"uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAgAAAABCAIAAABsYngUAAAAGklEQVR4nCXFsQEAAAjDIPL/0XWQhQbyw4QDLhoDAblFzgkAAAAASUVORK5CYII="}],
  "samplers": [{"wrapS": 33071, "wrapT": 33071}],
  "textures": [{"source": 0, "sampler": 0}],
  "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "material": 0}]}],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseGltf(data, "test.gltf", {});
        ASSERT_TRUE(mesh);
        EXPECT_GT(mesh->vertices.size(), 3u);
        EXPECT_LE(mesh->indices.size() / 3, static_cast<size_t>(MaxModelTriangles));
        bool red = false;
        bool blue = false;
        for (const ModelVertex& v : mesh->vertices)
        {
            red = red || (v.color[0] > 0.6f && v.color[2] < 0.3f);
            blue = blue || (v.color[2] > 0.6f && v.color[0] < 0.3f);
        }
        EXPECT_TRUE(red);
        EXPECT_TRUE(blue);
    }

    TEST(Meshes, GltfNormalMapDarkensATiltedFace)
    {
        // Two triangles on a white picture. The first's normal is flat, so the
        // albedo stays; the second tilts away from the bake light and darkens.
        const std::string text = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"byteLength": 120, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAQAAAAAAAAAAAAABAQAAAAAAAAAAAAAAAQAAAgD8AAAAAAACAPgAAAD8AAIA+AAAAPwAAgD4AAAA/AABAPwAAAD8AAEA/AAAAPwAAQD8AAAA/"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 72}, {"buffer": 0, "byteOffset": 72, "byteLength": 48}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 6, "type": "VEC3", "min": [0, 0, 0], "max": [3, 1, 0]},
    {"bufferView": 1, "componentType": 5126, "count": 6, "type": "VEC2"}],
  "images": [
    {"uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAIAAAB7QOjdAAAAD0lEQVR4nGP8//8/AwMDAA7/Av+4xZ6ZAAAAAElFTkSuQmCC"},
    {"uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAIAAAB7QOjdAAAAD0lEQVR4nGNsaPhfz9AIAAuIAwFiErlRAAAAAElFTkSuQmCC"}],
  "samplers": [{"wrapS": 33071, "wrapT": 33071}],
  "textures": [{"source": 0, "sampler": 0}, {"source": 1, "sampler": 0}],
  "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "normalTexture": {"index": 1}}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "material": 0}]}],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseGltf(data, "test.gltf", {});
        ASSERT_TRUE(mesh);
        ASSERT_EQ(mesh->vertices.size(), 6u);
        for (size_t i = 0; i < 6; ++i)
        {
            const float* color = mesh->vertices[i].color;
            if (i < 3)
            {
                EXPECT_GT(color[0], 0.85f) << i;
            }
            else
            {
                EXPECT_LT(color[0], 0.7f) << i;
            }
        }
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

    TEST(Meshes, GltfBaseColorFactorIsLinearLight)
    {
        // One triangle, no texture: linear 0.5 grey, 0.2 blue and black.
        const std::string text = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"byteLength": 36, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}],
  "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}],
  "materials": [{"pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.2, 0, 1]}}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
  "nodes": [{"mesh": 0}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseGltf(data, "test.gltf", {});
        ASSERT_TRUE(mesh);
        ASSERT_EQ(mesh->vertices.size(), 3u);
        EXPECT_TRUE(mesh->colored);
        EXPECT_NEAR(mesh->vertices[0].color[0], 0.7354f, 1e-3f);
        EXPECT_NEAR(mesh->vertices[0].color[1], 0.4845f, 1e-3f);
        EXPECT_NEAR(mesh->vertices[0].color[2], 0.0f, 1e-6f);
    }

    TEST(Meshes, GltfNormalsTurnWithTheirNode)
    {
        // A triangle facing +z on a node turned -90 degrees about x, as
        // Blender's z-up exports are: it faces up (+y) once placed.
        const std::string text = R"({
  "asset": {"version": "2.0"},
  "buffers": [{"byteLength": 72, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/"}],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 36}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"}],
  "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}}]}],
  "nodes": [{"mesh": 0, "rotation": [-0.70710678, 0, 0, 0.70710678], "scale": [2, 2, 2]}],
  "scenes": [{"nodes": [0]}],
  "scene": 0
})";
        const std::vector<uint8_t> data(text.begin(), text.end());
        const auto mesh = ParseGltf(data, "test.gltf", {});
        ASSERT_TRUE(mesh);
        ASSERT_EQ(mesh->vertices.size(), 3u);
        for (const ModelVertex& v : mesh->vertices)
        {
            EXPECT_NEAR(v.normal[0], 0.0f, 1e-4f);
            EXPECT_NEAR(v.normal[1], 1.0f, 1e-4f);
            EXPECT_NEAR(v.normal[2], 0.0f, 1e-4f);
        }
        // The positions turned the same way: (0, 1, 0) went to (0, 0, -2).
        EXPECT_NEAR(mesh->vertices[2].position[2], -2.0f, 1e-4f);
    }

    namespace
    {
        // A glTF of one mesh: `buffer`, `accessors` and `primitive` are its JSON; view 0 is
        // the buffer's first 36 bytes (three positions), view 1 the 6 after (three indices).
        std::optional<ModelMesh> ParseTriangle(const std::string& buffer, const std::string& accessors, const std::string& primitive,
            ReadSiblingFn readSibling = {})
        {
            const std::string text = R"({"asset": {"version": "2.0"}, "buffers": [)" + buffer + R"(],
  "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 6}],
  "accessors": [)" + accessors + R"(],
  "meshes": [{"primitives": [)" + primitive + R"(]}], "nodes": [{"mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0})";
            const std::vector<uint8_t> data(text.begin(), text.end());
            return ParseGltf(data, "test.gltf", std::move(readSibling));
        }

        constexpr const char* Positions = R"({"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]})";
        // Positions, then the indices 0, 1, 9: the last is past the three vertices.
        constexpr const char* WithBadIndex =
            R"({"byteLength": 44, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAABAAkAAAA="})";
    }

    TEST(Meshes, GltfIndicesPastTheVerticesAreRefused)
    {
        const std::string accessors = std::string(Positions) + R"(, {"bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR"})";
        const auto mesh = ParseTriangle(WithBadIndex, accessors, R"({"attributes": {"POSITION": 0}, "indices": 1})");
        EXPECT_TRUE(!mesh || mesh->vertices.empty());
        if (mesh)
        {
            for (const uint32_t index : mesh->indices)
            {
                EXPECT_LT(index, mesh->vertices.size());
            }
        }
    }

    TEST(Meshes, GltfAccessorsLongerThanTheirBufferAreRefused)
    {
        // 300 vertices claimed in a view of 36 bytes: reading them would run off the buffer.
        const auto mesh = ParseTriangle(WithBadIndex, R"({"bufferView": 0, "componentType": 5126, "count": 300, "type": "VEC3"})",
            R"({"attributes": {"POSITION": 0}})");
        EXPECT_FALSE(mesh);
    }

    TEST(Meshes, GltfBuffersInFilesComeOnlyFromBesideTheModel)
    {
        std::vector<std::string> asked;
        auto sibling = [&](std::string_view name) -> std::optional<std::vector<uint8_t>> {
            asked.emplace_back(name);
            if (name != "tri.bin")
            {
                return std::nullopt;
            }
            std::vector<uint8_t> bytes(44, 0);
            const float positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
            std::memcpy(bytes.data(), positions, sizeof positions);
            return bytes;
        };
        // A file beside it loads, through readSibling.
        const auto mesh = ParseTriangle(R"({"byteLength": 44, "uri": "tri.bin"})", Positions, R"({"attributes": {"POSITION": 0}})", sibling);
        ASSERT_TRUE(mesh);
        EXPECT_EQ(mesh->vertices.size(), 3u);
        // Any other path is asked of readSibling too (which refuses it), never opened by cgltf itself.
        EXPECT_FALSE(ParseTriangle(R"({"byteLength": 44, "uri": "/etc/hostname"})", Positions, R"({"attributes": {"POSITION": 0}})", sibling));
        EXPECT_FALSE(ParseTriangle(R"({"byteLength": 44, "uri": "tri.bin"})", Positions, R"({"attributes": {"POSITION": 0}})"));
        EXPECT_EQ(asked, (std::vector<std::string>{"tri.bin", "/etc/hostname"}));
    }

    TEST(Meshes, SimplifyKeepsTheShapeUnderTheLimit)
    {
        // A standing sheet as big as a fitted model, 20000 triangles.
        constexpr int Cells = 100;
        ModelMesh mesh;
        for (int row = 0; row <= Cells; ++row)
        {
            for (int column = 0; column <= Cells; ++column)
            {
                mesh.vertices.push_back({{column / float(Cells) - 0.5f, row * 1.8f / Cells, 0}, {0, 0, 1}, {1, 1, 1}});
            }
        }
        for (uint32_t row = 0; row < Cells; ++row)
        {
            for (uint32_t column = 0; column < Cells; ++column)
            {
                const uint32_t a = row * (Cells + 1) + column;
                const uint32_t b = a + 1;
                const uint32_t c = a + Cells + 1;
                const uint32_t d = c + 1;
                mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
            }
        }
        SimplifyModelMesh(mesh);
        const size_t triangles = mesh.indices.size() / 3;
        EXPECT_LE(triangles, MaxModelTriangles);
        EXPECT_GT(triangles, MaxModelTriangles / 4);
        for (size_t t = 0; t < triangles; ++t)
        {
            const uint32_t* corner = &mesh.indices[t * 3];
            EXPECT_TRUE(corner[0] != corner[1] && corner[1] != corner[2] && corner[0] != corner[2]);
            EXPECT_TRUE(std::all_of(corner, corner + 3, [&](uint32_t i) { return i < mesh.vertices.size(); }));
        }
        float top = 0;
        float left = 0;
        for (const ModelVertex& v : mesh.vertices)
        {
            top = std::max(top, v.position[1]);
            left = std::min(left, v.position[0]);
        }
        EXPECT_GT(top, 1.7f);
        EXPECT_LT(left, -0.45f);
    }

    TEST(Meshes, IsModelFileByExtension)
    {
        EXPECT_TRUE(IsModelFile("ship.glb"));
        EXPECT_TRUE(IsModelFile("Part.STL"));
        EXPECT_FALSE(IsModelFile("notes.txt"));
    }
}
