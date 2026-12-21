#pragma once

#include "Peer.h"

#include <cmath>
#include <string>
#include <vector>

namespace Gibson
{
    constexpr float PercentScale = 100.0f;

    // The words for a door's state, and what it says on hover.
    std::string PeerStateText(const PeerView& peer);
    // "Sending 3 of 8".
    // How bright the amber of a computer being updated is at `now` (seconds): a slow breath between a third and full glow.
    inline float UpdatePulse(float now)
    {
        constexpr float PeriodSeconds = 1.6f;
        constexpr float Floor = 0.35f;
        constexpr float TwoPi = 6.2831853f;
        return Floor + (1 - Floor) * (0.5f + 0.5f * std::sin(now * TwoPi / PeriodSeconds));
    }

    std::string SendingText(const PeerView& peer);
    // "Generating 42%" ("Generating" before any progress) for the job running
    // on it, "Generating 3 jobs" when it runs several; empty when none. The
    // door adds the label of a lone job, shortened.
    std::string GeneratingText(const PeerView& peer);
    // Its jobs' progress together (the mean of those that report any); negative when none does.
    float GeneratingProgress(const PeerView& peer);
    std::string PeerDetail(const PeerView& peer, double now);
    // A pad figure's hover card: for `job`'s figure its progress and time
    // left, what its worker makes, and, for this computer's own job, its last
    // log lines ("Waiting: ..." under it when jobs wait and there is no room);
    // for a free slot (`job` null) whether it is ready and the workers listed.
    // `worker` is the figure's worker type (null when not listed).
    std::string WorkerDetail(const PeerView& peer, const PeerWorker* worker, const PeerGenJob* job, double now);
}
