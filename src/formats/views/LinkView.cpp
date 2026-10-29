#include "LinkView.h"

namespace Gibson
{
    std::string LinkView::Describe(const Entry& entry, const ViewContext&) const
    {
        return entry.uri;
    }

    Menu LinkView::ItemMenu(Place) const
    {
        return {{{"_Open", "open"}}, {{"_Edit…", "edit"}, {"_Remove from World", "remove"}}, {{"_Copy Address", "copy-path"}}};
    }
}
