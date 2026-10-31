#include "PeerDirectory.h"

#include "Names.h"

namespace Gibson
{
    const PeerView* PeerDirectory::Find(const std::string& fingerprint) const
    {
        for (const PeerView& peer : m_peers)
        {
            if (peer.fingerprint == fingerprint)
            {
                return &peer;
            }
        }
        return nullptr;
    }

    std::string PeerDirectory::NameOf(const std::string& fingerprint) const
    {
        const PeerView* peer = Find(fingerprint);
        return peer ? peer->name : ShortFingerprint(fingerprint);
    }
}
