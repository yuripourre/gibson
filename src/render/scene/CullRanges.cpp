#include "CullRanges.h"

#include "EntryAnimations.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        // Room for growing in past full size (EaseOutBack) around an entry's box.
        constexpr float CullMargin = 0.4f;
    }

    InstanceRange ItemRange(const Item& item, uint32_t first)
    {
        const float half = item.footprint / 2 + CullMargin;
        return {{item.x - half, -CullMargin, item.z - half},
            {item.x + half, item.top + EntryAnimations::SelectLift + CullMargin, item.z + half}, first, static_cast<uint32_t>(item.partCount)};
    }

    CullRanges BuildCullRanges(const Layout& layout, const std::vector<int>& firstInstance)
    {
        CullRanges cull;
        cull.rangeOf.assign(firstInstance.size(), -1);
        const bool grid = layout.cols > 0;
        int lastRow = -1;
        for (const Item& item : layout.items)
        {
            const InstanceRange box = ItemRange(item, static_cast<uint32_t>(firstInstance[static_cast<size_t>(item.index)]));
            InstanceRange* last = cull.ranges.empty() ? nullptr : &cull.ranges.back();
            if (grid && last && item.row == lastRow && last->first + last->count == box.first)
            {
                last->min = {std::min(last->min.x, box.min.x), std::min(last->min.y, box.min.y), std::min(last->min.z, box.min.z)};
                last->max = {std::max(last->max.x, box.max.x), std::max(last->max.y, box.max.y), std::max(last->max.z, box.max.z)};
                last->count += box.count;
            }
            else
            {
                cull.ranges.push_back(box);
            }
            cull.rangeOf[static_cast<size_t>(item.index)] = static_cast<int>(cull.ranges.size()) - 1;
            lastRow = item.row;
        }
        return cull;
    }
}
