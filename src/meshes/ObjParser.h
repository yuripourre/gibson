#pragma once

#include "ModelMesh.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Gibson
{
    using ReadSiblingFn = std::function<std::optional<std::vector<uint8_t>>(std::string_view relativePath)>;

    std::optional<ModelMesh> ParseObj(std::span<const uint8_t> objData, ReadSiblingFn readSibling);
}
