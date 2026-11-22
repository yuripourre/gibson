#pragma once

#include "ModelMesh.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    inline constexpr uint32_t MeshCacheVersion = 1;
    inline constexpr char MeshCacheMagic[4] = {'G', 'B', 'M', '1'};

    std::vector<uint8_t> EncodeMesh(const ModelMesh& mesh);
    // Empty when the blob is missing, wrong magic, or a version mismatch; or
    // when it does not hold what it claims (counts past its end, an index past
    // the vertices, more than MaxModelTriangles, a number that is not finite),
    // as a mesh sent by another computer might.
    std::optional<ModelMesh> DecodeMesh(const std::vector<uint8_t>& data);
}
