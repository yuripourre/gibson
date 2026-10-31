#include "StlParser.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string_view>

namespace Gibson
{
    namespace
    {
        constexpr float DefaultColor[3] = {0.75f, 0.75f, 0.78f};

        void StlToYUp(float x, float y, float z, float out[3])
        {
            // Z-up to Y-up: x stays, y' = z, z' = -y
            out[0] = x;
            out[1] = z;
            out[2] = -y;
        }

        void StlNormalToYUp(float nx, float ny, float nz, float out[3])
        {
            out[0] = nx;
            out[1] = nz;
            out[2] = -ny;
        }

        void AddTriangle(ModelMesh& mesh, const float p0[3], const float p1[3], const float p2[3], const float n[3])
        {
            const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            for (int i = 0; i < 3; ++i)
            {
                ModelVertex v{};
                const float* p = i == 0 ? p0 : (i == 1 ? p1 : p2);
                v.position[0] = p[0];
                v.position[1] = p[1];
                v.position[2] = p[2];
                v.normal[0] = n[0];
                v.normal[1] = n[1];
                v.normal[2] = n[2];
                v.color[0] = DefaultColor[0];
                v.color[1] = DefaultColor[1];
                v.color[2] = DefaultColor[2];
                mesh.vertices.push_back(v);
                mesh.indices.push_back(base + static_cast<uint32_t>(i));
            }
        }

        bool ParseBinary(std::span<const uint8_t> data, ModelMesh& mesh)
        {
            if (data.size() < 84)
            {
                return false;
            }
            uint32_t count = 0;
            std::memcpy(&count, data.data() + 80, 4);
            const size_t need = 84 + static_cast<size_t>(count) * 50;
            if (data.size() < need)
            {
                return false;
            }
            mesh.vertices.reserve(static_cast<size_t>(count) * 3);
            mesh.indices.reserve(static_cast<size_t>(count) * 3);
            const uint8_t* p = data.data() + 84;
            for (uint32_t t = 0; t < count; ++t)
            {
                float n[3], v0[3], v1[3], v2[3];
                std::memcpy(n, p, 12);
                std::memcpy(v0, p + 12, 12);
                std::memcpy(v1, p + 24, 12);
                std::memcpy(v2, p + 36, 12);
                p += 50;
                float yn[3], y0[3], y1[3], y2[3];
                StlNormalToYUp(n[0], n[1], n[2], yn);
                StlToYUp(v0[0], v0[1], v0[2], y0);
                StlToYUp(v1[0], v1[1], v1[2], y1);
                StlToYUp(v2[0], v2[1], v2[2], y2);
                AddTriangle(mesh, y0, y1, y2, yn);
            }
            return !mesh.vertices.empty();
        }

        bool ParseAscii(std::string_view text, ModelMesh& mesh)
        {
            std::istringstream in{std::string(text)};
            std::string word;
            float n[3]{};
            float v0[3]{}, v1[3]{}, v2[3]{};
            int vert = 0;
            while (in >> word)
            {
                if (word == "facet")
                {
                    in >> word;
                    if (word != "normal")
                    {
                        continue;
                    }
                    in >> n[0] >> n[1] >> n[2];
                    vert = 0;
                }
                else if (word == "vertex")
                {
                    float p[3];
                    in >> p[0] >> p[1] >> p[2];
                    StlToYUp(p[0], p[1], p[2], vert == 0 ? v0 : (vert == 1 ? v1 : v2));
                    ++vert;
                    if (vert == 3)
                    {
                        float yn[3];
                        StlNormalToYUp(n[0], n[1], n[2], yn);
                        AddTriangle(mesh, v0, v1, v2, yn);
                    }
                }
            }
            return !mesh.vertices.empty();
        }
    }

    std::optional<ModelMesh> ParseStl(std::span<const uint8_t> data, bool binaryHint)
    {
        ModelMesh mesh;
        mesh.colored = false;
        const bool looksBinary = data.size() >= 84 && (binaryHint || !std::string_view(reinterpret_cast<const char*>(data.data()), std::min(data.size(), size_t{5})).starts_with("solid"));
        if (looksBinary && ParseBinary(data, mesh))
        {
            return mesh;
        }
        mesh.vertices.clear();
        mesh.indices.clear();
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        if (ParseAscii(text, mesh))
        {
            return mesh;
        }
        return std::nullopt;
    }
}
