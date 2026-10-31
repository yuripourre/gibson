#include "Layout.h"

#include "ModelMesh.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Rows are spaced by the height of the row in front: seen from above at
        // an angle, a tall block hides the floor (and the name lying on it)
        // behind it.
        constexpr float RowBase = 2.0f;
        constexpr float RowPerHeight = 1.35f;
        constexpr float MinRow = 2.4f;
    }

    Shape ShapeOf(const Entry& entry, const FormatRegistry& formats)
    {
        Shape shape;
        if (entry.mesh)
        {
            shape.footprint = std::max(entry.mesh->size.x, entry.mesh->size.z);
            shape.top = entry.mesh->size.y;
            shape.partCount = 0;
        }
        else
        {
            formats.Of(entry).model->Build(entry, shape);
        }
        if (!entry.symlinkTarget.empty())
        {
            const float footprint = shape.footprint;
            shape.Add({0.32f, 0.08f, shape.top + 0.02f, PartStyle::Accent});
            shape.footprint = footprint;
        }
        return shape;
    }

    namespace
    {
        Item ItemFor(const Entry& entry, int index, const FormatRegistry& formats)
        {
            Item item;
            static_cast<Shape&>(item) = ShapeOf(entry, formats);
            item.index = index;
            return item;
        }
    }

    void SortEntries(std::vector<Entry>& entries, const FormatRegistry& formats)
    {
        std::stable_sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
            // Commands another computer shares come first, before the folders.
            const bool commandA = formats.Runs(a);
            const bool commandB = formats.Runs(b);
            if (commandA != commandB)
            {
                return commandA;
            }
            const bool folderA = formats.IsFolder(a);
            const bool folderB = formats.IsFolder(b);
            if (folderA != folderB)
            {
                return folderA;
            }
            return a.sortKey < b.sortKey;
        });
    }

    Layout ComputeLayout(const std::vector<Entry>& entries, const FormatRegistry& formats)
    {
        Layout layout;
        const int count = static_cast<int>(entries.size());
        // A bit wider than deep, which suits landscape screens.
        layout.cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(count * 1.5))));
        layout.rows = std::max(1, (count + layout.cols - 1) / layout.cols);
        layout.items.reserve(count);

        std::vector<float> rowTops(layout.rows, 0.0f);
        for (int index = 0; index < count; ++index)
        {
            Item item = ItemFor(entries[index], index, formats);
            item.col = index % layout.cols;
            item.row = index / layout.cols;
            item.x = (item.col - (layout.cols - 1) / 2.0f) * Cell;
            rowTops[item.row] = std::max(rowTops[item.row], item.top);
            layout.items.push_back(item);
        }

        // Row 0 is at the back (-z); each following row steps toward the camera.
        std::vector<float> rowZ(layout.rows, 0.0f);
        for (int r = 1; r < layout.rows; ++r)
        {
            rowZ[r] = rowZ[r - 1] + std::max(MinRow, RowBase + RowPerHeight * rowTops[r]);
        }
        const float span = rowZ[layout.rows - 1];
        for (Item& item : layout.items)
        {
            item.z = rowZ[item.row] - span / 2;
        }

        layout.width = layout.cols * Cell;
        layout.depth = span + Cell;
        return layout;
    }

    Layout PlacedLayout(const std::vector<Entry>& entries, const std::vector<std::pair<float, float>>& positions, const FormatRegistry& formats)
    {
        Layout layout;
        layout.items.reserve(entries.size());
        float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (size_t index = 0; index < entries.size(); ++index)
        {
            Item item = ItemFor(entries[index], static_cast<int>(index), formats);
            item.x = positions[index].first;
            item.z = positions[index].second;
            const float half = item.footprint / 2;
            minX = std::min(minX, item.x - half);
            maxX = std::max(maxX, item.x + half);
            minZ = std::min(minZ, item.z - half);
            maxZ = std::max(maxZ, item.z + half);
            layout.items.push_back(item);
        }
        if (entries.empty())
        {
            minX = maxX = minZ = maxZ = 0;
        }
        layout.cols = layout.rows = 0;
        layout.width = maxX - minX + Cell;
        layout.depth = maxZ - minZ + Cell;
        layout.centerX = (minX + maxX) / 2;
        layout.centerZ = (minZ + maxZ) / 2;
        return layout;
    }

    PadRect PadBounds(const Layout& layout, float padding)
    {
        float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (const Item& item : layout.items)
        {
            const float half = item.footprint / 2;
            minX = std::min(minX, item.x - half);
            maxX = std::max(maxX, item.x + half);
            minZ = std::min(minZ, item.z - half);
            maxZ = std::max(maxZ, item.z + half);
        }
        if (layout.items.empty())
        {
            minX = maxX = minZ = maxZ = 0;
        }
        return {minX - padding, maxX + padding, minZ - padding, maxZ + padding};
    }

    bool InsidePad(const PadRect& pad, float x, float z)
    {
        return x >= pad.minX && x <= pad.maxX && z >= pad.minZ && z <= pad.maxZ;
    }

    void ShiftLayout(Layout& layout, float dx, float dz)
    {
        for (Item& item : layout.items)
        {
            item.x += dx;
            item.z += dz;
        }
        layout.centerX += dx;
        layout.centerZ += dz;
    }

    void FinishLayoutBounds(Layout& layout)
    {
        float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (const Item& item : layout.items)
        {
            const float half = item.footprint / 2;
            minX = std::min(minX, item.x - half);
            maxX = std::max(maxX, item.x + half);
            minZ = std::min(minZ, item.z - half);
            maxZ = std::max(maxZ, item.z + half);
        }
        if (layout.items.empty())
        {
            minX = maxX = minZ = maxZ = 0;
        }
        layout.width = maxX - minX + Cell;
        layout.depth = maxZ - minZ + Cell;
        layout.centerX = (minX + maxX) / 2;
        layout.centerZ = (minZ + maxZ) / 2;
    }

    std::pair<float, float> PadAnchorBehind(const Layout& worldLayout)
    {
        const float frontZ = worldLayout.centerZ + worldLayout.depth / 2;
        return {worldLayout.centerX - worldLayout.width / 2, frontZ + Cell};
    }

    Layout AlignGridTopLeft(Layout grid, float leftX, float backZ)
    {
        if (grid.items.empty())
        {
            return grid;
        }
        float minX = 1e30f, minZ = 1e30f;
        for (const Item& item : grid.items)
        {
            const float half = item.footprint / 2;
            minX = std::min(minX, item.x - half);
            minZ = std::min(minZ, item.z - half);
        }
        ShiftLayout(grid, leftX - minX, backZ - minZ);
        FinishLayoutBounds(grid);
        return grid;
    }

    Layout MergeWorldAndPadLayouts(Layout world, Layout pad, size_t worldEntryCount)
    {
        Layout merged;
        merged.items = std::move(world.items);
        merged.items.insert(merged.items.end(), pad.items.begin(), pad.items.end());
        merged.cols = 0;
        merged.rows = 0;
        FinishLayoutBounds(merged);
        (void)worldEntryCount;
        return merged;
    }

    const Item* LayoutItemFor(const Layout& layout, int entryIndex)
    {
        for (const Item& item : layout.items)
        {
            if (item.index == entryIndex)
            {
                return &item;
            }
        }
        return nullptr;
    }

    Item* LayoutItemFor(Layout& layout, int entryIndex)
    {
        for (Item& item : layout.items)
        {
            if (item.index == entryIndex)
            {
                return &item;
            }
        }
        return nullptr;
    }
}
