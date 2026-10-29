#pragma once

#include "Tint.h"

namespace Gibson
{
    // A folder: a wide, low base with a stack of thin pages on top hinting
    // at how full it is (one page, then one more per doubling, up to four).
    class FolderModel : public TintedModel
    {
    public:
        static constexpr float Width = 1.6f;
        static constexpr int MaxPages = 4;

        using TintedModel::TintedModel;
        void Build(const Entry& entry, Shape& shape) const override;

        static int PagesFor(int childCount);
    };
}
