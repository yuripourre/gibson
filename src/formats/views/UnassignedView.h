#pragma once

#include "FileFormat.h"

namespace Gibson
{
    class UnassignedView : public FormatView
    {
    public:
        std::string Describe(const Entry& entry, const ViewContext& context) const override;
        Menu ItemMenu(Place place) const override;
    };
}
