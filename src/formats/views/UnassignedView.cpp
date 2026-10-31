#include "UnassignedView.h"

namespace Gibson
{
    std::string UnassignedView::Describe(const Entry& entry, const ViewContext&) const
    {
        const std::string label = entry.name.empty() ? "Icon" : entry.name;
        return label + "\nNot pointing at anything yet. Right-click to assign it.";
    }

    Menu UnassignedView::ItemMenu(Place place) const
    {
        if (place != Place::World)
        {
            return {};
        }
        return {{{"Assign _File…", "assign-file"}, {"Assign F_older…", "assign-folder"}, {"Assign _Web Link…", "assign-url"},
                    {"Assign _Command…", "assign-command"}},
            {{"Rena_me Label…", "edit"}, {"_Remove from World", "remove"}}};
    }
}
