#pragma once

// Where files fetched from other computers are kept to be opened: a folder
// that is emptied at start, with a cap on how much it may hold.

#include "Channel.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace Gibson
{
    constexpr uint64_t MaxCacheBytes = 1024ull * 1024 * 1024;

    class FetchCache
    {
    public:
        explicit FetchCache(std::string folder)
            : m_folder{std::move(folder)}
        {
        }

        const std::string& Folder() const { return m_folder; }
        // Makes the folder and empties it.
        void Reset() const;

        // Reads `size` bytes from `channel` into a new file for `relative`
        // from `fingerprint`. On success `pathOrError` is the file's path.
        bool Store(Channel& channel, const std::string& fingerprint, const std::string& relative, uint64_t size, std::string& pathOrError);

    private:
        bool HasRoomFor(uint64_t size) const;

        std::string m_folder;
        std::atomic<uint64_t> m_bytes{0};
    };
}
