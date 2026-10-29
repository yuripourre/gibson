#include "GatewayView.h"

#include <gio/gio.h>

namespace Gibson
{
    std::string GatewayView::Describe(const Entry& entry, const ViewContext&) const
    {
        if (entry.uri == WorldUri)
        {
            return "Back to the world";
        }
        g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
        g_autofree char* name = g_file_get_parse_name(file);
        return std::string("Up to ") + name;
    }

    Menu GatewayView::ItemMenu(Place) const
    {
        return {{{"_Open", "open"}}};
    }
}
