#pragma once

#include "Entry.h"
#include "FormatRegistry.h"

#include <gio/gio.h>

namespace Gibson
{
    // Turns what Gio knows of a file into an Entry: its name, sort key,
    // format, size and date, where a symlink points, and what its format
    // shows on top (child count, thumbnail, app icon). Safe on any thread.
    class EntryReader
    {
    public:
        // The file attributes Fill needs; query them all.
        static const char* const Attributes;

        // Formats must outlive the reader.
        explicit EntryReader(const FormatRegistry& formats)
            : m_formats{formats}
        {
        }

        // `showHidden` decides whether a folder's hidden files count.
        void Fill(Entry& entry, GFileInfo* info, GFile* file, bool showHidden) const;

    private:
        const FormatRegistry& m_formats;
    };
}
