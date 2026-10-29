#pragma once

#include "Tint.h"

namespace Gibson
{
    // A web link: a slim pylon holding up a disc, which is what it stands on.
    class PylonModel : public TintedModel
    {
    public:
        using TintedModel::TintedModel;
        void Build(const Entry& entry, Shape& shape) const override;
    };
}
