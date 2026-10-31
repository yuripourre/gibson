#pragma once

#include "Peer.h"

#include <string>

namespace Gibson
{
    constexpr float PercentScale = 100.0f;

    // The words for a door's state, and what it says on hover.
    std::string PeerStateText(const PeerView& peer);
    // "Sending 3 of 8".
    std::string SendingText(const PeerView& peer);
    std::string PeerDetail(const PeerView& peer, double now);
}
