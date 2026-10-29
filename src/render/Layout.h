#pragma once

#include "Entry.h"
#include "Shape.h"

#include <array>
#include <utility>
#include <vector>

namespace Gibson
{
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
