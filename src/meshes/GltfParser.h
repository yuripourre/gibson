#pragma once

#include "ModelMesh.h"
#include "ObjParser.h"

#include <optional>
#include <span>
#include <string_view>

namespace Gibson
{
    // `pathHint` is the source path (for buffer and sibling resolution).
    std::optional<ModelMesh> ParseGltf(std::span<const uint8_t> data, std::string_view pathHint, ReadSiblingFn readSibling);
}
