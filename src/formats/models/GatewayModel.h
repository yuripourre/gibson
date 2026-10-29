#pragma once

#include "Tint.h"

namespace Gibson
{
    // The way out: a threshold, two posts and a roof, as wide as a folder.
    class GatewayModel : public TintedModel
    {
    public:
        using TintedModel::TintedModel;
        void Build(const Entry& entry, Shape& shape) const override;
    };
}
