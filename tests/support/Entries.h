#pragma once

// Entries for tests, as a listing would give them.

#include "Entry.h"

#include <string>

namespace Gibson::TestSupport
{
    // An entry as a listing would give it; the name doubles as the sort key.
    inline Entry MakeEntry(const std::string& name, Kind kind = Kind::Other, double size = 0, int childCount = 0)
    {
        Entry entry;
        entry.name = name;
        entry.sortKey = name;
        entry.uri = "file:///test/" + name;
        entry.kind = kind;
        entry.size = size;
        entry.childCount = childCount;
        return entry;
    }
}
