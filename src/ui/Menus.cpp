#include "Menus.h"

#include "FormatNames.h"

namespace Gibson
{
    Menu FloorMenu(const FloorContext& context)
    {
        if (context.inWorld)
        {
            return {{{"Add _File…", "add-file"}, {"Add F_older…", "add-folder"}, {"Add _Web Link…", "add-url"}, {"Add _Command…", "add-command"}},
                {{"_Go to Folder…", "go-to"}, {context.walking ? "Stop _Walking" : "_Walk Around", "walk"}}, {{"_Refresh", "refresh"}}};
        }
        Menu menu{{{"New _Folder…", "new-folder"}, {"Add This Folder to _World", "add-to-world"}},
            {{"_Go to Folder…", "go-to"}, {"Open in _Files", "show-in-files"}, {"_Copy Path", "copy-path"}}, {}};
        if (context.canGoUp)
        {
            menu.back().push_back({"_Up", "up"});
        }
        menu.back().push_back({"_Refresh", "refresh"});
        return menu;
    }

    Menu EntryMenu(const FormatRegistry& formats, const Entry& entry, Place place)
    {
        Menu menu = formats.Of(entry).view->ItemMenu(place);
        if (place != Place::World || formats.RoleOf(entry) == Role::Gateway)
        {
            return menu;
        }
        MenuSection look{{"Change _Look…", "change-look"}};
        if (!entry.model.empty())
        {
            look.push_back({"_Default Look", "default-look"});
        }
        menu.insert(menu.begin(), look);
        return menu;
    }
}
