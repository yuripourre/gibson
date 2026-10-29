#pragma once

#include "FileFormat.h"

namespace Gibson
{
    // A web link: its address; opened in the browser, edited in place.
    class LinkView : public FormatView
    {
    public:
        std::string Describe(const Entry& entry, const ViewContext& context) const override;
        Menu ItemMenu(Place place) const override;
    };
}
