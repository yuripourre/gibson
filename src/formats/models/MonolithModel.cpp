#include "MonolithModel.h"

namespace Gibson
{
    void MonolithModel::Build(const Entry&, Shape& shape) const
    {
        shape.Add({0.95f, 1.55f, 0});
        shape.Add({0.75f, 0.05f, 1.55f, PartStyle::Accent});
    }
}
