#pragma once

#include "ModelMesh.h"
#include "ObjParser.h"

#include <optional>
#include <span>
#include <string_view>

namespace Gibson
{
    // `pathHint` is the source file's name. Buffers and images in other files come
    // only through `readSibling`, by a name beside the model.
    std::optional<ModelMesh> ParseGltf(std::span<const uint8_t> data, std::string_view pathHint, ReadSiblingFn readSibling);
}
