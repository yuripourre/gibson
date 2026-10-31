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

    // The folder pad on the floor while browsing (for hit tests and a border).
    struct PadRect
    {
        float minX{};
        float maxX{};
        float minZ{};
        float maxZ{};
    };

    constexpr float PadBorderPadding = 0.35f;

    PadRect PadBounds(const Layout& layout, float padding = PadBorderPadding);
    bool InsidePad(const PadRect& pad, float x, float z);

    void ShiftLayout(Layout& layout, float dx, float dz);
    void FinishLayoutBounds(Layout& layout);

    // The room above the pad's grid for the way up and the breadcrumb.
    constexpr float PadHeaderDepth = 2.6f;

    // Where the pad's top-left corner sits in front of the world (left x, back z).
    std::pair<float, float> PadAnchorBehind(const Layout& worldLayout);

    // A grid layout shifted so its left edge is at leftX and its back edge at
    // backZ. Item indices are unchanged.
    Layout AlignGridTopLeft(Layout grid, float leftX, float backZ);

    // World items first, then pad items; each item.index is its entry index.
    Layout MergeWorldAndPadLayouts(Layout world, Layout pad, size_t worldEntryCount);

    // The layout item for entry `index`, or nullptr.
    const Item* LayoutItemFor(const Layout& layout, int entryIndex);
    Item* LayoutItemFor(Layout& layout, int entryIndex);

    constexpr float Cell = 2.2f;
}
