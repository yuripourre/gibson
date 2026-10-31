#pragma once

#include "ModelMesh.h"

#include <optional>
#include <span>
#include <string>

namespace Gibson
{
    // STL is Z-up; positions are rotated to Gibson's Y-up.
    std::optional<ModelMesh> ParseStl(std::span<const uint8_t> data, bool binaryHint);
}
