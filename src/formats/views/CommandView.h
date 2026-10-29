#pragma once

#include "FileFormat.h"

namespace Gibson
{
    // A command: its command line and how its last run is going; run in a
    // terminal, edited in place.
    class CommandView : public FormatView
    {
    public:
        std::string Describe(const Entry& entry, const ViewContext& context) const override;
        Menu ItemMenu(Place place) const override;
    };
}
