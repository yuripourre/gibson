#include "FolderModel.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        constexpr float BaseHeight = 0.3f;
        constexpr float PageWidth = 1.36f;
        constexpr float PageHeight = 0.06f;
        constexpr float PageGap = 0.035f;
    }

    int FolderModel::PagesFor(int childCount)
    {
        return childCount <= 0 ? 0 : std::min(MaxPages, 1 + static_cast<int>(std::floor(std::log2(childCount))));
    }

    void FolderModel::Build(const Entry& entry, Shape& shape) const
    {
        shape.Add({Width, BaseHeight, 0, PartStyle::Casing});
        for (int page = 0; page < PagesFor(entry.childCount); ++page)
        {
            shape.Add({PageWidth, PageHeight, BaseHeight + PageGap + static_cast<float>(page) * (PageHeight + PageGap), PartStyle::Page});
        }
    }
}
