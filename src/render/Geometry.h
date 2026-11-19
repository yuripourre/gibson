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

    // How round a block's vertical edges are, as a share of its unit size:
    // scaled with the block, so a wide pad's corners are wide ellipses.
    inline constexpr float BlockCornerRadius = 0.16f;

    // A unit block with rounded vertical edges: x and z span [-0.5, 0.5], y
    // spans [0, 1]. Every file and folder is an instance of it. The underside
    // is never visible and is left open.
    Mesh RoundedBox(float radius = BlockCornerRadius, int segments = 5);
}
