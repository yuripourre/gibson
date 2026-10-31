#pragma once

#include "ModelMesh.h"

namespace Gibson
{
    // Recenters to stand on y=0, centers x/z, scales to ModelFootprint and MaxModelHeight.
    // Computes missing normals when needed.
    void FitModelMesh(ModelMesh& mesh);
}
