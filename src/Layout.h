#pragma once

#include "FsService.h"

#include <array>
#include <vector>

namespace Gibson
{
    // A block or one of a folder's "pages". The unit block spans x/z in
    // [-0.5, 0.5] and y in [0, 1]; parts scale it.
    struct Part
    {
        float width;
        float height;
        float y;
        bool page;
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
    };

    // Folders first, then by name in the file manager's natural order.
    void SortEntries(std::vector<Entry>& entries);

    // The camera looks from +z toward -z, so the first row sits at the back
    // (-z) and columns run left to right along +x, matching reading order.
    Layout ComputeLayout(const std::vector<Entry>& entries);

    constexpr float Cell = 2.2f;
}
