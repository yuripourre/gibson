#include "Places.h"

#include "FormatNames.h"
#include "Layout.h"

#include <gio/gio.h>

namespace Gibson
{
    std::vector<Entry> RoomEntries(std::vector<Entry> listed, const Folder& up, const FormatRegistry& formats)
    {
        SortEntries(listed, formats);
        Entry door;
        door.name = "↑ " + up.name;
        door.uri = up.uri;
        door.format = formats.ByName(FormatNames::Gateway);
        listed.insert(listed.begin(), std::move(door));
        return listed;
    }

    WorldEntries WorldScene(const std::vector<WorldObject>& objects, std::vector<Entry> stats, const std::string& root,
        const FormatRegistry& formats)
    {
        WorldEntries world = EntriesForObjects(objects, std::move(stats), formats);
        g_autoptr(GFile) rootFile = g_file_new_for_path(root.c_str());
        if (g_autoptr(GFile) parent = g_file_get_parent(rootFile))
        {
            g_autofree char* parentUri = g_file_get_uri(parent);
            const std::vector<Folder> chain = AncestorChain(parentUri, {}, g_get_home_dir());
            AddGateway(world, parentUri, chain.back().name, formats);
        }
        return world;
    }

    Destination DestinationFor(const std::string& uri, Role role)
    {
        if (role == Role::Container)
        {
            return {uri, {}, true};
        }
        g_autoptr(GFile) file = g_file_new_for_uri(uri.c_str());
        g_autoptr(GFile) parent = g_file_get_parent(file);
        g_autofree char* parentUri = parent ? g_file_get_uri(parent) : nullptr;
        if (parentUri == nullptr)
        {
            return {};
        }
        return {parentUri, uri, true};
    }
}
