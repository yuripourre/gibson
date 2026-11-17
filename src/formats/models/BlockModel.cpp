#include "BlockModel.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    float BlockModel::HeightFor(double size)
    {
        return 0.3f + static_cast<float>(std::log10(std::max(0.0, size) + 1)) * 0.22f;
    }

    void BlockModel::Build(const Entry& entry, Shape& shape) const
    {
        // A dark body, and the format's color in a lit plate on top.
        constexpr float ScreenHeight = 0.05f;
        constexpr float ScreenWidth = 0.8f;
        const float height = HeightFor(entry.size);
        shape.Add({Width, height - ScreenHeight, 0, PartStyle::Casing});
        shape.Add({Width * ScreenWidth, ScreenHeight, height - ScreenHeight, PartStyle::Screen});
        shape.footprint = Width;
    }
}
