#pragma once

#include "Tint.h"

namespace Gibson
{
    // A plain file: one block, taller for bigger files. Heights grow with
    // the log of the size, so a 1 GB file is about twice as tall as a 1 KB
    // one rather than a skyscraper.
    class BlockModel : public TintedModel
    {
    public:
        static constexpr float Width = 1.05f;

        using TintedModel::TintedModel;
        void Build(const Entry& entry, Shape& shape) const override;

        static float HeightFor(double size);
    };
}
