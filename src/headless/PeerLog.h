#pragma once

// What a headless Gibson writes to its log as the other computers come and go:
// one line per change that matters to whoever reads the journal (paired,
// forgotten, online, gone), never one per stats update.

#include "Peer.h"

#include <map>
#include <string>
#include <vector>

namespace Gibson
{
    struct PeerMark
    {
        std::string name;
        bool paired{};
        PeerState state{PeerState::Unpaired};

        bool operator==(const PeerMark&) const = default;
    };

    using PeerMarks = std::map<std::string, PeerMark>;

    // How a door's state reads in the log ("online", "asleep"...).
    std::string PeerStateWord(PeerState state);

    // The lines for going from `before` to `peers` (this computer left out),
    // and `before` updated to what was said. Strangers get one line when first
    // heard; computers that drop out of the list say nothing more.
    std::vector<std::string> PeerChanges(PeerMarks& before, const std::vector<PeerView>& peers);
}
