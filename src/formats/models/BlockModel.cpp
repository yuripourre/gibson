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
        shape.Add({Width, HeightFor(entry.size), 0});
    }
}
