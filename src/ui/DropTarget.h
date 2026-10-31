#pragma once

// What a drag of files over the scene would do if dropped.

#include "Peer.h"

#include <string>

namespace Gibson
{
    enum class DropKind
    {
        // Onto the floor: files join the world.
        World,
        // Onto a door: sent to that computer.
        Door,
        // Anywhere in another computer's room: sent to it.
        Room,
        // Onto a door that cannot take files (this computer, unpaired, off).
        Refused,
    };

    struct DropDecision
    {
        DropKind kind{DropKind::World};
        // The computer it goes to (Door and Room), or the door refusing.
        std::string fingerprint;
    };

    // `door` is the computer whose door is under the pointer, if any;
    // `roomFingerprint` the computer whose room we are in, or empty.
    DropDecision DecideDrop(const PeerView* door, const std::string& roomFingerprint);

    // The words under a door during a drag: what a drop would do, or why not.
    std::string DropHint(const PeerView& peer, bool accepted, int count);
}
