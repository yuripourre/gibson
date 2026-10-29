#pragma once

// What the context menu offers, as data (Popups shows it).

#include "FormatRegistry.h"

namespace Gibson
{
    // Where a right-click on the bare floor happened.
    struct FloorContext
    {
        // In the world, rather than inside a folder.
        bool inWorld{};
        bool walking{};
        // A room with somewhere to go up to.
        bool canGoUp{};
    };

    // The floor's menu: adding things to the world, or acting on the folder.
    Menu FloorMenu(const FloorContext& context);

    // An entry's menu, from its format's view.
    Menu EntryMenu(const FormatRegistry& formats, const Entry& entry, Place place);
}
