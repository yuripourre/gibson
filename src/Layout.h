#pragma once

#include "FsService.h"

#include <array>
#include <utility>
#include <vector>

namespace Gibson
{
    enum class PartStyle
    {
        Body,
        // A folder's page: the body color, lightened.
        Page,
        // The kind's accent color.
        Accent,
    };

    // A block or one of a folder's "pages". The unit block spans x/z in
    // [-0.5, 0.5] and y in [0, 1]; parts scale it and sit `dx`/`dz` off the
    // item's center.
    struct Part
    {
        float width;
        float height;
        float y;
        PartStyle style{PartStyle::Body};
        float dx{};
        float dz{};
    };

    struct Item
    {
        int index;
        int col;
        int row;
        float x;
        float z;
        float footprint;
        float top;
        std::array<Part, 5> parts;
        int partCount;
    };

    struct Layout
    {
        std::vector<Item> items;
        int cols{1};
        int rows{1};
        float width{};
        float depth{};
        // Middle of the occupied area (the grid is always centered on 0).
        float centerX{};
        float centerZ{};
    };

    // Folders first, then by name in the file manager's natural order.
    void SortEntries(std::vector<Entry>& entries);

    // The camera looks from +z toward -z, so the first row sits at the back
    // (-z) and columns run left to right along +x, matching reading order.
    Layout ComputeLayout(const std::vector<Entry>& entries);

    // Free placement: entry i stands at positions[i] (x, z).
    Layout PlacedLayout(const std::vector<Entry>& entries, const std::vector<std::pair<float, float>>& positions);

    constexpr float Cell = 2.2f;
}
