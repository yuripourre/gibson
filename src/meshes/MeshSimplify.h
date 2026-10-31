#pragma once

#include "ModelMesh.h"

namespace Gibson
{
    // Reduces triangle count with spatial vertex clustering, down to MaxModelTriangles.
    void SimplifyModelMesh(ModelMesh& mesh);
}
