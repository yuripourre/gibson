#include "Places.h"

#include "FormatNames.h"
#include "Layout.h"

#include <gio/gio.h>

#include <algorithm>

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
        const FormatRegistry& formats, const ObjectKindRegistry& kinds)
    {
        WorldEntries world = EntriesForObjects(objects, std::move(stats), formats, kinds);
        g_autoptr(GFile) rootFile = g_file_new_for_path(root.c_str());
        if (g_autoptr(GFile) parent = g_file_get_parent(rootFile))
        {
            g_autofree char* parentUri = g_file_get_uri(parent);
            const std::vector<Folder> chain = AncestorChain(parentUri, {}, g_get_home_dir());
            AddGateway(world, parentUri, chain.back().name, formats);
        }
        return world;
    }

    Destination DestinationFor(const std::string& uri, const FormatTraits& traits)
    {
        if (traits.IsFolder())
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

    std::vector<Entry> FilterListedForPad(std::vector<Entry> listed, const std::vector<WorldObject>& objects, const ObjectKindRegistry& kinds)
    {
        std::erase_if(listed, [&](const Entry& entry) {
            return std::any_of(objects.begin(), objects.end(), [&](const WorldObject& object) {
                return kinds.Of(object).FileBacked() && object.target == entry.uri;
            });
        });
        return listed;
    }

    BrowseScene ComposeBrowseScene(WorldEntries world, std::vector<Entry> listed, const Folder& up, float padLeftX, float padBackZ,
        const std::vector<WorldObject>& objects, const FormatRegistry& formats, const ObjectKindRegistry& kinds)
    {
        BrowseScene scene;
        listed = FilterListedForPad(std::move(listed), objects, kinds);
        std::vector<Entry> padEntries = RoomEntries(std::move(listed), up, formats);
        scene.worldLayout = PlacedLayout(world.entries, world.positions, formats);
        scene.padStart = world.entries.size();
        scene.entries = std::move(world.entries);
        scene.entries.insert(scene.entries.end(), padEntries.begin(), padEntries.end());

        // The way up stands in the header row at the grid's right edge; the
        // folder's own entries form the grid below, from the top-left corner.
        const std::vector<Entry> gridEntries(padEntries.begin() + 1, padEntries.end());
        Layout grid = ComputeLayout(gridEntries, formats);
        for (Item& item : grid.items)
        {
            item.index += static_cast<int>(scene.padStart) + 1;
        }
        grid = AlignGridTopLeft(std::move(grid), padLeftX, padBackZ + PadHeaderDepth);
        float gridRight = padLeftX + Cell;
        for (const Item& item : grid.items)
        {
            gridRight = std::max(gridRight, item.x + item.footprint / 2);
        }
        Item gateway = ComputeLayout({padEntries.front()}, formats).items.front();
        gateway.index = static_cast<int>(scene.padStart);
        gateway.x = gridRight - gateway.footprint / 2;
        gateway.z = padBackZ + gateway.footprint / 2;

        Layout padGrid;
        padGrid.items.push_back(gateway);
        padGrid.items.insert(padGrid.items.end(), grid.items.begin(), grid.items.end());
        FinishLayoutBounds(padGrid);
        scene.padLayout = padGrid;
        scene.pad = PadBounds(padGrid);
        scene.layout = MergeWorldAndPadLayouts(scene.worldLayout, padGrid, scene.padStart);
        return scene;
    }
}
