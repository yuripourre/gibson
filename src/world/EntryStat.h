#pragma once

#include "EntryReader.h"

#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // Looks up given files (the world's objects) on a worker thread.
    class EntryStat
    {
    public:
        explicit EntryStat(const EntryReader& reader)
            : m_reader{reader}
        {
        }

        // Entries come back on the main thread in the same order, with
        // `missing` set for those that no longer exist.
        void Stat(std::vector<std::string> uris, std::function<void(std::vector<Entry> entries)> done);

    private:
        const EntryReader& m_reader;
    };
}
