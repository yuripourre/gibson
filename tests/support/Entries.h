#pragma once

// Entries for tests, as a listing would give them.

#include "BuiltinFormats.h"
#include "Entry.h"
#include "FormatNames.h"

#include <string>
#include <string_view>

namespace Gibson::TestSupport
{
    // The built-in formats, made once.
    inline const FormatRegistry& TestFormats()
    {
        static const FormatRegistry formats = MakeBuiltinFormats();
        return formats;
    }

    // An entry as a listing would give it; the name doubles as the sort key.
    inline Entry MakeEntry(const std::string& name, std::string_view format = FormatNames::Other, double size = 0, int childCount = 0)
    {
        Entry entry;
        entry.name = name;
        entry.sortKey = name;
        entry.uri = "file:///test/" + name;
        entry.format = TestFormats().ByName(format);
        entry.size = size;
        entry.childCount = childCount;
        return entry;
    }
}
