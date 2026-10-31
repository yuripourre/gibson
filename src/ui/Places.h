#pragma once

// What a room and the world show, and where Go to Folder leads: the
// navigator's decisions, without the waiting.

#include "FormatRegistry.h"
#include "Layout.h"
#include "Navigation.h"
#include "World.h"
#include "WorldEntries.h"

#include <string>
#include <vector>

namespace Gibson
{
    // A folder as a room: its entries sorted (folders first), and the way
    // back out (to `up`) standing first, at the start of the grid.
    std::vector<Entry> RoomEntries(std::vector<Entry> listed, const Folder& up, const FormatRegistry& formats);

    // The world's objects as entries (given the lookups of their files), with
    // a gateway up to the folder above `root`, the folder the world was made
    // from (none when `root` has no parent).
    WorldEntries WorldScene(const std::vector<WorldObject>& objects, std::vector<Entry> stats, const std::string& root,
        const FormatRegistry& formats, const ObjectKindRegistry& kinds = BuiltinKinds());

    // Where going to `uri` leads: a folder opens as is; a file opens its
    // folder with the file selected.
    struct Destination
    {
        std::string folderUri;
        std::string focusUri;
        bool valid{};
    };
    Destination DestinationFor(const std::string& uri, const FormatTraits& traits);

    // Drops listed files that already have a world object (not the up gateway).
    std::vector<Entry> FilterListedForPad(std::vector<Entry> listed, const std::vector<WorldObject>& objects,
        const ObjectKindRegistry& kinds = BuiltinKinds());

    // World objects plus a folder grid on the pad in front of them.
    struct BrowseScene
    {
        std::vector<Entry> entries;
        Layout layout;
        // For the landscape district, without the pad.
        Layout worldLayout;
        Layout padLayout;
        size_t padStart{};
        PadRect pad{};
    };
    BrowseScene ComposeBrowseScene(WorldEntries world, std::vector<Entry> listed, const Folder& up, float padCenterX, float padBackZ,
        const std::vector<WorldObject>& objects, const FormatRegistry& formats, const ObjectKindRegistry& kinds = BuiltinKinds());
}
