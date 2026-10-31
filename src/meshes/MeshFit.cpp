#include "MeshFit.h"

#include "MeshLimits.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Gibson
{
    namespace
    {
        void ComputeNormals(ModelMesh& mesh)
        {
            for (ModelVertex& v : mesh.vertices)
            {
                v.normal[0] = v.normal[1] = v.normal[2] = 0;
            }
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                const uint32_t i0 = mesh.indices[i];
                const uint32_t i1 = mesh.indices[i + 1];
                const uint32_t i2 = mesh.indices[i + 2];
                if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size())
                {
                    continue;
                }
                const ModelVertex& a = mesh.vertices[i0];
                const ModelVertex& b = mesh.vertices[i1];
                const ModelVertex& c = mesh.vertices[i2];
                const Vec3 e1{b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2]};
                const Vec3 e2{c.position[0] - a.position[0], c.position[1] - a.position[1], c.position[2] - a.position[2]};
                const Vec3 n = Cross(e1, e2);
                for (uint32_t idx : {i0, i1, i2})
                {
                    mesh.vertices[idx].normal[0] += n.x;
                    mesh.vertices[idx].normal[1] += n.y;
                    mesh.vertices[idx].normal[2] += n.z;
                }
            }
            for (ModelVertex& v : mesh.vertices)
            {
                const Vec3 n = Normalize({v.normal[0], v.normal[1], v.normal[2]});
                v.normal[0] = n.x;
                v.normal[1] = n.y;
                v.normal[2] = n.z;
            }
        }

        bool NeedsNormals(const ModelMesh& mesh)
        {
            for (const ModelVertex& v : mesh.vertices)
            {
                const float len = std::sqrt(v.normal[0] * v.normal[0] + v.normal[1] * v.normal[1] + v.normal[2] * v.normal[2]);
                if (len < 1e-4f)
                {
                    return true;
                }
            }
            return mesh.vertices.empty();
        }
    }

    void FitModelMesh(ModelMesh& mesh)
    {
        if (mesh.vertices.empty())
        {
            mesh.size = {};
            return;
        }
        if (NeedsNormals(mesh))
        {
            ComputeNormals(mesh);
        }

        float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (const ModelVertex& v : mesh.vertices)
        {
            minX = std::min(minX, v.position[0]);
            maxX = std::max(maxX, v.position[0]);
            minY = std::min(minY, v.position[1]);
            maxY = std::max(maxY, v.position[1]);
            minZ = std::min(minZ, v.position[2]);
            maxZ = std::max(maxZ, v.position[2]);
        }
        const float cx = (minX + maxX) / 2;
        const float cz = (minZ + maxZ) / 2;
        const float spanX = std::max(maxX - minX, 1e-6f);
        const float spanY = std::max(maxY - minY, 1e-6f);
        const float spanZ = std::max(maxZ - minZ, 1e-6f);
        const float scale = std::min(ModelFootprint / std::max(spanX, spanZ), MaxModelHeight / spanY);

        for (ModelVertex& v : mesh.vertices)
        {
            v.position[0] = (v.position[0] - cx) * scale;
            v.position[1] = (v.position[1] - minY) * scale;
            v.position[2] = (v.position[2] - cz) * scale;
        }

        minX = maxX = minY = maxY = minZ = maxZ = 0;
        minX = 1e30f;
        maxX = -1e30f;
        minY = 1e30f;
        maxY = -1e30f;
        minZ = 1e30f;
        maxZ = -1e30f;
        for (const ModelVertex& v : mesh.vertices)
        {
            minX = std::min(minX, v.position[0]);
            maxX = std::max(maxX, v.position[0]);
            minY = std::min(minY, v.position[1]);
            maxY = std::max(maxY, v.position[1]);
            minZ = std::min(minZ, v.position[2]);
            maxZ = std::max(maxZ, v.position[2]);
        }
        mesh.size = {maxX - minX, maxY - minY, maxZ - minZ};
        if (mesh.size.x < ModelFootprint * 0.5f && mesh.size.z < ModelFootprint * 0.5f)
        {
            mesh.size.x = mesh.size.z = ModelFootprint;
        }
    }
}
