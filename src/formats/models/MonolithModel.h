#pragma once

#include "Tint.h"

namespace Gibson
{
    // A command: a dark monolith with a lit screen along its top.
    class MonolithModel : public TintedModel
    {
    public:
        using TintedModel::TintedModel;
        void Build(const Entry& entry, Shape& shape) const override;
    };
}
