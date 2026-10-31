#pragma once

#include "ShareService.h"

#include <string>
#include <vector>

namespace Gibson
{
    // The computers last seen on the network, and what to call them.
    class PeerDirectory
    {
    public:
        void Set(std::vector<PeerView> peers) { m_peers = std::move(peers); }
        const std::vector<PeerView>& All() const { return m_peers; }
        // Null when there is no such computer.
        const PeerView* Find(const std::string& fingerprint) const;
        // The computer's name, or a short form of its fingerprint when not known.
        std::string NameOf(const std::string& fingerprint) const;

    private:
        std::vector<PeerView> m_peers;
    };
}
