#pragma once

// Which computer a request for a model goes to: pure functions over the doors.

#include "Peer.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // An id the server lists matches the one asked for when they are equal, or only the tag differs
    // by being the default one ("llama3.2" and "llama3.2:latest").
    bool LlmModelMatches(std::string_view advertised, std::string_view requested);

    // Whether the computer may be sent requests: this one, or a paired one that is online.
    bool LlmReachable(const PeerView& peer);

    // Every reachable computer that serves `model`, narrowed to `pin` when one is given (a name, case
    // ignored, or the start of a fingerprint). Self first, then in the order given.
    std::vector<PeerView> LlmNodesFor(const std::vector<PeerView>& peers, std::string_view model, std::string_view pin);

    // The nodes among those that can take a request now: not in `tried`, with fewer than `perNodeCap`
    // requests in flight (`inFlight`, by fingerprint). Fewest in flight first, then this computer, then
    // starting at `rotation` so ties are spread.
    std::vector<PeerView> LlmCandidates(const std::vector<PeerView>& peers, std::string_view model, std::string_view pin,
        const std::map<std::string, int>& inFlight, int perNodeCap, const std::set<std::string>& tried, unsigned rotation);
}
