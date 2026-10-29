#include "PylonModel.h"

namespace Gibson
{
    void PylonModel::Build(const Entry&, Shape& shape) const
    {
        shape.Add({0.62f, 0.08f, 0});
        shape.Add({0.2f, 0.95f, 0.08f});
        shape.Add({0.9f, 0.1f, 1.03f, PartStyle::Accent});
        // The disc is the widest part.
        shape.footprint = 0.9f;
    }
}
