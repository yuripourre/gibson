#include "GatewayModel.h"

#include "FolderModel.h"

namespace Gibson
{
    void GatewayModel::Build(const Entry&, Shape& shape) const
    {
        shape.Add({FolderModel::Width, 0.06f, 0, PartStyle::Accent});
        shape.Add({0.16f, 1.1f, 0.06f, PartStyle::Body, -0.62f, 0});
        shape.Add({0.16f, 1.1f, 0.06f, PartStyle::Body, 0.62f, 0});
        shape.Add({1.5f, 0.1f, 1.16f, PartStyle::Accent});
    }
}
