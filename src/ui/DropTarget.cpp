#include "DropTarget.h"

namespace Gibson
{
    DropDecision DecideDrop(const PeerView* door, const std::string& roomFingerprint)
    {
        if (door)
        {
            const bool takes = !door->self && door->paired && Reachable(*door);
            return {takes ? DropKind::Door : DropKind::Refused, door->fingerprint};
        }
        if (!roomFingerprint.empty())
        {
            return {DropKind::Room, roomFingerprint};
        }
        return {};
    }

    std::string DropHint(const PeerView& peer, bool accepted, int count)
    {
        if (accepted)
        {
            if (count <= 0)
            {
                return "Drop to send";
            }
            return "Send " + std::to_string(count) + (count == 1 ? " file" : " files");
        }
        if (peer.self)
        {
            return "Already here";
        }
        if (!peer.paired)
        {
            return "Pair first";
        }
        return "Cannot send now";
    }
}
