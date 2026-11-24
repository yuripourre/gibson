#include "Geometry.h"

#include "VecMath.h"

namespace Gibson
{
    Mesh RoundedBox(float radius, int segments)
    {
        struct OutlinePoint
        {
            float x, z, nx, nz;
        };

        const float inner = 0.5f - radius;
        const float corners[4][2] = {{inner, inner}, {-inner, inner}, {-inner, -inner}, {inner, -inner}};
        std::vector<OutlinePoint> outline;
        for (int corner = 0; corner < 4; ++corner)
        {
            for (int s = 0; s <= segments; ++s)
            {
                const float angle = (corner + static_cast<float>(s) / segments) * Pi / 2;
                const float nx = std::cos(angle);
                const float nz = std::sin(angle);
                outline.push_back({corners[corner][0] + radius * nx, corners[corner][1] + radius * nz, nx, nz});
            }
        }

        Mesh mesh;
        const auto count = static_cast<uint16_t>(outline.size());

        // Side walls: a bottom and a top vertex per outline point, smooth normals.
        for (const auto& p : outline)
        {
            mesh.vertices.push_back({{p.x, 0, p.z}, {p.nx, 0, p.nz}});
            mesh.vertices.push_back({{p.x, 1, p.z}, {p.nx, 0, p.nz}});
        }
        for (uint16_t i = 0; i < count; ++i)
        {
            const auto j = static_cast<uint16_t>((i + 1) % count);
            const uint16_t b0 = i * 2, t0 = b0 + 1, b1 = j * 2, t1 = b1 + 1;
            // Counter-clockwise seen from outside.
            mesh.indices.insert(mesh.indices.end(), {b0, t0, t1, b0, t1, b1});
        }

        // Top cap: a fan around the center.
        const auto center = static_cast<uint16_t>(mesh.vertices.size());
        mesh.vertices.push_back({{0, 1, 0}, {0, 1, 0}});
        for (const auto& p : outline)
        {
            mesh.vertices.push_back({{p.x, 1, p.z}, {0, 1, 0}});
        }
        for (uint16_t i = 0; i < count; ++i)
        {
            const auto a = static_cast<uint16_t>(center + 1 + i);
            const auto b = static_cast<uint16_t>(center + 1 + (i + 1) % count);
            mesh.indices.insert(mesh.indices.end(), {center, b, a});
        }
        return mesh;
    }
}
