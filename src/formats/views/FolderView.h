#pragma once

#include "FileView.h"

namespace Gibson
{
    // A folder: how many items it holds; opened in the file manager rather
    // than shown in it.
    class FolderView : public FileView
    {
    public:
        Menu ItemMenu(Place place) const override;

    protected:
        std::string Headline(const Entry& entry) const override;
    };
}
