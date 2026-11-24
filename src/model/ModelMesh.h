#pragma once

#include "VecMath.h"

#include <cstdint>
#include <vector>

namespace Gibson
{
    struct ModelVertex
    {
        float position[3];
        float normal[3];
        float color[3];
    };

    // A mesh fitted for a world icon: stands on y=0, centered in x/z.
    struct ModelMesh
    {
        std::vector<ModelVertex> vertices;
        std::vector<uint32_t> indices;
        // Width and depth of the footprint, and height (after fitting).
        Vec3 size{};
        // Vertex colors came from the file (OBJ Kd, glTF baseColor/COLOR_0).
        bool colored{};
    };
}
