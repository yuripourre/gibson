#include "MeshSimplify.h"

#include "MeshLimits.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace Gibson
{
    namespace
    {
        uint64_t QuantKey(float x, float y, float z, float cell)
        {
            const int ix = static_cast<int>(std::floor(x / cell));
            const int iy = static_cast<int>(std::floor(y / cell));
            const int iz = static_cast<int>(std::floor(z / cell));
            return (static_cast<uint64_t>(ix & 0x1fffff) << 42) | (static_cast<uint64_t>(iy & 0x1fffff) << 21) | static_cast<uint64_t>(iz & 0x1fffff);
        }

        void Cluster(ModelMesh& mesh, float cell)
        {
            std::unordered_map<uint64_t, uint32_t> map;
            std::vector<ModelVertex> out;
            out.reserve(mesh.vertices.size());
            std::vector<uint32_t> remap(mesh.vertices.size());
            for (size_t i = 0; i < mesh.vertices.size(); ++i)
            {
                const ModelVertex& v = mesh.vertices[i];
                const uint64_t key = QuantKey(v.position[0], v.position[1], v.position[2], cell);
                const auto it = map.find(key);
                if (it == map.end())
                {
                    const uint32_t idx = static_cast<uint32_t>(out.size());
                    map.emplace(key, idx);
                    out.push_back(v);
                    remap[i] = idx;
                }
                else
                {
                    remap[i] = it->second;
                }
            }
            // Triangles whose corners fell into one cell are a point or a
            // line now: drop them, or the count never falls.
            std::vector<uint32_t> kept;
            kept.reserve(mesh.indices.size());
            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
            {
                uint32_t corner[3];
                bool valid = true;
                for (size_t k = 0; k < 3; ++k)
                {
                    const uint32_t idx = mesh.indices[t + k];
                    valid = valid && idx < remap.size();
                    corner[k] = valid ? remap[idx] : 0;
                }
                if (valid && corner[0] != corner[1] && corner[1] != corner[2] && corner[0] != corner[2])
                {
                    kept.insert(kept.end(), corner, corner + 3);
                }
            }
            mesh.indices = std::move(kept);
            mesh.vertices = std::move(out);
        }

        uint32_t TriangleCount(const ModelMesh& mesh)
        {
            return static_cast<uint32_t>(mesh.indices.size() / 3);
        }
    }

    void SimplifyModelMesh(ModelMesh& mesh)
    {
        if (TriangleCount(mesh) <= MaxModelTriangles)
        {
            return;
        }
        float cell = 0.002f;
        for (int pass = 0; pass < 24 && TriangleCount(mesh) > MaxModelTriangles; ++pass)
        {
            Cluster(mesh, cell);
            cell *= 1.35f;
        }
        if (mesh.indices.size() > MaxModelTriangles * 3)
        {
            mesh.indices.resize(static_cast<size_t>(MaxModelTriangles) * 3);
        }
    }
}
