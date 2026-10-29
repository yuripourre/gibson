#pragma once

#include "FileFormat.h"

namespace Gibson
{
    // The way out: where it leads; it can only be gone through.
    class GatewayView : public FormatView
    {
    public:
        std::string Describe(const Entry& entry, const ViewContext& context) const override;
        Menu ItemMenu(Place place) const override;
    };
}
