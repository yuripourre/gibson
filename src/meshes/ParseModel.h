#pragma once

#include "ModelMesh.h"
#include "ObjParser.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Gibson
{
    std::optional<ModelMesh> ParseModelBytes(std::span<const uint8_t> data, std::string_view fileName, ReadSiblingFn readSibling);

    // Parse, fit to icon size, and simplify.
    std::optional<ModelMesh> PrepareModel(ModelMesh mesh);
}
