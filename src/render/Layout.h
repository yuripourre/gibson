#pragma once

#include "Entry.h"
#include "FormatRegistry.h"
#include "Shape.h"

#include <array>
#include <utility>
#include <vector>

namespace Gibson
{
    // An entry's shape where the layout put it.
    struct Item : Shape
    {
        int index{};
        int col{};
        int row{};
        float x{};
        float z{};
    };

    // An entry's shape, from its format's model, with a small tag on top when
    // it is a symbolic link.
    Shape ShapeOf(const Entry& entry, const FormatRegistry& formats);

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

    // Containers (folders) first, then by name in the file manager's natural order.
    void SortEntries(std::vector<Entry>& entries, const FormatRegistry& formats);

    // The camera looks from +z toward -z, so the first row sits at the back
    // (-z) and columns run left to right along +x, matching reading order.
    Layout ComputeLayout(const std::vector<Entry>& entries, const FormatRegistry& formats);

    // Free placement: entry i stands at positions[i] (x, z).
    Layout PlacedLayout(const std::vector<Entry>& entries, const std::vector<std::pair<float, float>>& positions, const FormatRegistry& formats);

    constexpr float Cell = 2.2f;
}
