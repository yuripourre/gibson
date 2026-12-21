#pragma once

// The peer book as worker threads and the main thread share it: every access
// takes the lock, and changes are saved at once.

#include "PeerBook.h"

#include <mutex>
#include <string>

namespace Gibson
{
    class GuardedPeerBook
    {
    public:
        explicit GuardedPeerBook(std::string path)
            : m_book{std::move(path)}
        {
        }

        void Load();
        bool IsPaired(const std::string& fingerprint) const;
        bool IsBlocked(const std::string& fingerprint) const;
        // The paired computers, as of now.
        std::vector<KnownPeer> Paired() const;
        // The name a paired computer gave, or empty.
        std::string NameOf(const std::string& fingerprint) const;
        // The account ssh logs in as there, or empty.
        std::string UserOf(const std::string& fingerprint) const;

        // Pairs (or refreshes) a computer; the name is made safe to show.
        void Pair(const std::string& fingerprint, const std::string& name, const std::string& address, double now, const std::string& user = {},
            uint16_t port = 0);
        void Forget(const std::string& fingerprint);
        // Blocks a computer, which also forgets it.
        void Block(const std::string& fingerprint);
        // Writes the addresses and times the table learned.
        void SaveWith(const std::vector<KnownPeer>& known);
        // Where a paired computer's island stands; saved at once.
        bool SetIslandPlace(const std::string& fingerprint, float x, float z);
        // Whether its island is pinned; saved at once.
        bool SetIslandLocked(const std::string& fingerprint, bool locked);

    private:
        mutable std::mutex m_mutex;
        PeerBook m_book;
    };
}
