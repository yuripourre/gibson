#include "CommandView.h"

namespace Gibson
{
    std::string CommandView::Describe(const Entry&, const ViewContext& context) const
    {
        return context.commandLine + "\n" + (context.commandStatus.empty() ? "Double-click to run it in a terminal" : context.commandStatus);
    }

    Menu CommandView::ItemMenu(Place) const
    {
        return {{{"_Run", "open"}}, {{"_Edit…", "edit"}, {"_Remove from World", "remove"}}, {{"_Copy Command", "copy-path"}}};
    }
}
