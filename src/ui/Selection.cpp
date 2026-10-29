#include "Selection.h"

#include <cmath>

namespace Gibson
{
    int NextSelection(const Layout& layout, int selected, int dx, int dz)
    {
        const int count = static_cast<int>(layout.items.size());
        if (count == 0)
        {
            return -1;
        }
        if (selected < 0 || selected >= count)
        {
            return 0;
        }
        if (layout.cols > 0)
        {
            const int next = selected + dx + dz * layout.cols;
            return next >= 0 && next < count ? next : -1;
        }
        const Item& from = layout.items[selected];
        int best = -1;
        float bestScore = 1e30f;
        for (const Item& item : layout.items)
        {
            const float ox = item.x - from.x, oz = item.z - from.z;
            const float along = ox * static_cast<float>(dx) + oz * static_cast<float>(dz);
            if (item.index == selected || along <= 0.1f)
            {
                continue;
            }
            const float score = along + std::fabs(ox * static_cast<float>(dz) - oz * static_cast<float>(dx)) * 2.5f;
            if (score < bestScore)
            {
                bestScore = score;
                best = item.index;
            }
        }
        return best;
    }
}
