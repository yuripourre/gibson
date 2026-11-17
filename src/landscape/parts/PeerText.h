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
    // "Generating 42%" ("Generating" before any progress) for the job running
    // on it; empty when none. The door adds its label, shortened.
    std::string GeneratingText(const PeerView& peer);
    std::string PeerDetail(const PeerView& peer, double now);
    // A worker figure's hover card: whether it is ready or busy (with the job's
    // progress and time left), what it makes, and, for this computer's own job,
    // its last log lines.
    std::string WorkerDetail(const PeerView& peer, const PeerWorker& worker, bool busy, double now);
}
