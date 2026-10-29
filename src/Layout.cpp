#include "Layout.h"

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
        constexpr float FolderWidth = 1.6f;
        constexpr float FolderHeight = 0.3f;
        constexpr float FileWidth = 1.05f;
        constexpr float PageWidth = 1.36f;
        constexpr float PageHeight = 0.06f;
        constexpr float PageGap = 0.035f;
        constexpr int MaxPages = 4;

        // Heights grow with the log of the size, so a 1 GB file is about twice
        // as tall as a 1 KB one rather than a skyscraper.
        float FileHeight(double size)
        {
            return 0.3f + static_cast<float>(std::log10(std::max(0.0, size) + 1)) * 0.22f;
        }

        // Folders get a stack of thin "pages" hinting at how full they are.
        int PageCount(int childCount)
        {
            return childCount <= 0 ? 0 : std::min(MaxPages, 1 + static_cast<int>(std::floor(std::log2(childCount))));
        }

        // The shape of one entry, centered on the origin.
        Item Shape(const Entry& entry)
        {
            Item item{};
            auto add = [&](Part part) {
                item.parts[item.partCount++] = part;
                item.top = std::max(item.top, part.y + part.height);
            };
            if (entry.parentDoor)
            {
                // A gateway back out: a threshold, two posts and a roof.
                add({FolderWidth, 0.06f, 0, PartStyle::Accent});
                add({0.16f, 1.1f, 0.06f, PartStyle::Body, -0.62f, 0});
                add({0.16f, 1.1f, 0.06f, PartStyle::Body, 0.62f, 0});
                add({1.5f, 0.1f, 1.16f, PartStyle::Accent});
                item.footprint = FolderWidth;
                return item;
            }
            switch (entry.kind)
            {
                case Kind::Folder:
                    add({FolderWidth, FolderHeight, 0});
                    for (int p = 0; p < PageCount(entry.childCount); ++p)
                    {
                        add({PageWidth, PageHeight, FolderHeight + PageGap + p * (PageHeight + PageGap), PartStyle::Page});
                    }
                    break;
                case Kind::Link:
                    // A slim pylon holding up a disc.
                    add({0.62f, 0.08f, 0});
                    add({0.2f, 0.95f, 0.08f});
                    add({0.9f, 0.1f, 1.03f, PartStyle::Accent});
                    break;
                case Kind::Command:
                    // A dark monolith with a lit screen along its top.
                    add({0.95f, 1.55f, 0});
                    add({0.75f, 0.05f, 1.55f, PartStyle::Accent});
                    break;
                default:
                    add({FileWidth, FileHeight(entry.size), 0});
                    break;
            }
            if (!entry.symlinkTarget.empty() && item.partCount < static_cast<int>(item.parts.size()))
            {
                // A small tag on top marks a link to somewhere else.
                add({0.32f, 0.08f, item.top + 0.02f, PartStyle::Accent});
            }
            item.footprint = item.parts[0].width;
            if (entry.kind == Kind::Link)
            {
                item.footprint = item.parts[2].width;
            }
            return item;
        }
    }

    void SortEntries(std::vector<Entry>& entries)
    {
        std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            const bool folderA = a.kind == Kind::Folder;
            const bool folderB = b.kind == Kind::Folder;
            if (folderA != folderB)
            {
                return folderA;
            }
            return a.sortKey < b.sortKey;
        });
    }

    Layout ComputeLayout(const std::vector<Entry>& entries)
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
            Item item = Shape(entries[index]);
            item.index = index;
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

    Layout PlacedLayout(const std::vector<Entry>& entries, const std::vector<std::pair<float, float>>& positions)
    {
        Layout layout;
        layout.items.reserve(entries.size());
        float minX = 1e30f, maxX = -1e30f, minZ = 1e30f, maxZ = -1e30f;
        for (size_t index = 0; index < entries.size(); ++index)
        {
            Item item = Shape(entries[index]);
            item.index = static_cast<int>(index);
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
}
