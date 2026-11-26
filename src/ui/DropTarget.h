#pragma once

// What a drag of files over the scene would do if dropped.

#include "Peer.h"

#include <string>
#include <vector>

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
        // Onto the screen that opens a picture or a video there.
        Show,
    };

    struct DropDecision
    {
        DropKind kind{DropKind::World};
        // The computer it goes to (Door, Room and Show), or the door refusing.
        std::string fingerprint;
        // The pointer is on that computer's screen, even when the drop is refused.
        bool screen{};
    };

    // `door` is the computer whose door is under the pointer, if any;
    // `roomFingerprint` the computer whose room we are in, or empty.
    // `onScreen` is that computer's show screen rather than the rest of its island.
    DropDecision DecideDrop(const PeerView* door, const std::string& roomFingerprint, bool onScreen = false);

    // The words under a door during a drag: what a drop would do, or why not.
    std::string DropHint(const PeerView& peer, bool accepted, int count);
    // The words on a screen during a drag. `media` is false when the files are not images or videos.
    std::string ShowHint(const PeerView& peer, bool accepted, int count, bool media);

    // Every item is a local file whose name is an image or a video. An empty list
    // (the drag has not said what it carries yet) counts as yes.
    bool ShowableDrop(const std::vector<std::string>& items);
}
