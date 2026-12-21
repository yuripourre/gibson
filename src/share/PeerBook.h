#pragma once

// peers.ini: the machines that were paired, and the ones that were blocked.

#include "PeerTable.h"

#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    class PeerBook
    {
    public:
        explicit PeerBook(std::string path)
            : m_path{std::move(path)}
        {
        }

        void Load();
        // Writes the file (mode 0600), atomically.
        bool Save() const;

        const std::vector<KnownPeer>& Paired() const { return m_paired; }
        const std::set<std::string>& Blocked() const { return m_blocked; }
        bool IsPaired(const std::string& fingerprint) const;
        bool IsBlocked(const std::string& fingerprint) const { return m_blocked.count(fingerprint) > 0; }

        // Adds or updates a paired peer.
        void Pair(const KnownPeer& peer);
        void Forget(const std::string& fingerprint);
        void Block(const std::string& fingerprint);
        // Replaces what is known about paired peers (addresses, times) from the table.
        void Update(const std::vector<KnownPeer>& known);
        // Where a paired computer's island stands in the landscape.
        bool SetIslandPlace(const std::string& fingerprint, float x, float z);
        // Whether its island is pinned in place.
        bool SetIslandLocked(const std::string& fingerprint, bool locked);

        std::string Serialize() const;
        void Parse(const std::string& data);

    private:
        std::string m_path;
        std::vector<KnownPeer> m_paired;
        std::set<std::string> m_blocked;
    };
}
