#pragma once

#include <cstdint>
#include <vector>

namespace Gibson
{
    struct MeshVertex
    {
        float position[3];
        float normal[3];
    };

    struct Mesh
    {
        std::vector<MeshVertex> vertices;
        std::vector<uint16_t> indices;
    };

    // A unit block with rounded vertical edges: x and z span [-0.5, 0.5], y
    // spans [0, 1]. Every file and folder is an instance of it. The underside
    // is never visible and is left open.
    Mesh RoundedBox(float radius = 0.16f, int segments = 5);
}
