#pragma once

#include "FileFormat.h"

namespace Gibson
{
    // A file: its size and date (where a symlink points, and that it is
    // missing when a placed file is gone); opened, renamed, trashed and
    // shown in the file manager.
    class FileView : public FormatView
    {
    public:
        std::string Describe(const Entry& entry, const ViewContext& context) const override;
        Menu ItemMenu(Place place) const override;

    protected:
        // The first line, before the date: the size, for a file.
        virtual std::string Headline(const Entry& entry) const;
    };
}
