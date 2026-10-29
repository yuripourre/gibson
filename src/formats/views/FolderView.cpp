#include "FolderView.h"

namespace Gibson
{
    std::string FolderView::Headline(const Entry& entry) const
    {
        // Listings stop counting at 100.
        if (entry.childCount >= 100)
        {
            return "100+ items";
        }
        return std::to_string(entry.childCount) + (entry.childCount == 1 ? " item" : " items");
    }

    Menu FolderView::ItemMenu(Place place) const
    {
        if (place == Place::World)
        {
            return {{{"_Open", "open"}, {"Open in _Files", "show-in-files"}}, {{"Rena_me Label…", "edit"}, {"_Remove from World", "remove"}},
                {{"_Copy Path", "copy-path"}}};
        }
        return {{{"_Open", "open"}, {"Open in _Files", "show-in-files"}, {"Add to _World", "add-to-world"}},
            {{"Rena_me…", "rename"}, {"Move to _Trash", "trash"}}, {{"_Copy Path", "copy-path"}}};
    }
}
