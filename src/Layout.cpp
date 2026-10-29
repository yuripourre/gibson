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
            const Entry& entry = entries[index];
            Item item{};
            item.index = index;
            item.col = index % layout.cols;
            item.row = index / layout.cols;
            item.x = (item.col - (layout.cols - 1) / 2.0f) * Cell;

            if (entry.kind == Kind::Folder)
            {
                item.parts[item.partCount++] = {FolderWidth, FolderHeight, 0, false};
                item.top = FolderHeight;
                for (int p = 0; p < PageCount(entry.childCount); ++p)
                {
                    const float y = FolderHeight + PageGap + p * (PageHeight + PageGap);
                    item.parts[item.partCount++] = {PageWidth, PageHeight, y, true};
                    item.top = y + PageHeight;
                }
            }
            else
            {
                item.top = FileHeight(entry.size);
                item.parts[item.partCount++] = {FileWidth, item.top, 0, false};
            }
            item.footprint = item.parts[0].width;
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
}
