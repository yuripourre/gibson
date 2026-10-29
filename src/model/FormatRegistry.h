#pragma once

#include "FileFormat.h"

#include <string_view>
#include <vector>

namespace Gibson
{
    // The formats the app knows. Made at startup and only read afterwards,
    // so listing threads may use it freely. The fallback (id 0) is what a
    // file is when no format matches, and what an unknown id resolves to.
    class FormatRegistry
    {
    public:
        explicit FormatRegistry(FileFormat fallback);

        // Adds a format and returns its id; a name already taken is refused
        // (and returns the fallback's id).
        FormatId Add(FileFormat format);

        // The format that fits `file` best: the highest score, the earlier
        // one on a tie, and the fallback when none scores.
        FormatId Match(const FileFacts& file) const;

        const FileFormat& Get(FormatId id) const;
        const FileFormat& Of(const Entry& entry) const { return Get(entry.format); }
        Role RoleOf(const Entry& entry) const { return Of(entry).traits.role; }
        // The id of the format called `name`, or the fallback's.
        FormatId ByName(std::string_view name) const;
        bool Has(std::string_view name) const;
        size_t Size() const { return m_formats.size(); }

    private:
        std::vector<FileFormat> m_formats;
    };
}
