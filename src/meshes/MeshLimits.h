#pragma once

namespace Gibson
{
    // Same width as BlockModel::Width (1.05f); kept here so meshes does not depend on formats.
    inline constexpr float ModelFootprint = 1.05f;
    inline constexpr float MaxModelHeight = 1.8f;
    inline constexpr uint32_t MaxModelTriangles = 8000;
}
