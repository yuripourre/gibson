#include "FileView.h"

#include "Format.h"

#include <gio/gio.h>

namespace Gibson
{
    std::string FileView::Headline(const Entry& entry) const
    {
        return FormatSize(entry.size);
    }

    std::string FileView::Describe(const Entry& entry, const ViewContext& context) const
    {
        if (entry.missing)
        {
            g_autoptr(GFile) file = g_file_new_for_uri(entry.uri.c_str());
            g_autofree char* path = g_file_get_path(file);
            return std::string("Missing: ") + (path ? path : entry.uri.c_str());
        }
        const std::string head = Headline(entry);
        const std::string when = entry.mtime > 0 ? FormatDate(entry.mtime, context.now) : "";
        std::string text = when.empty() ? head : head + "  ·  " + when;
        if (!entry.symlinkTarget.empty())
        {
            text += "\nLinks to " + entry.symlinkTarget;
        }
        return text;
    }

    Menu FileView::ItemMenu(Place place) const
    {
        if (place == Place::World)
        {
            return {{{"_Open", "open"}}, {{"Rena_me Label…", "edit"}, {"_Remove from World", "remove"}},
                {{"_Copy Path", "copy-path"}, {"Show in _Files", "show-in-files"}}};
        }
        return {{{"_Open", "open"}, {"Add to _World", "add-to-world"}}, {{"Rena_me…", "rename"}, {"Move to _Trash", "trash"}},
            {{"_Copy Path", "copy-path"}, {"Show in _Files", "show-in-files"}}};
    }
}
