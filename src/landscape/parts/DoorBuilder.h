#pragma once

#include "LandParts.h"
#include "Peer.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    // A files drag over one door: whether it is this one, and what it says.
    struct DoorDrop
    {
        bool dropping{};
        bool welcome{};
        std::string hint;
    };

    // A door at the front edge of an island (`frontZ`): a frame, a panel and a
    // lamp for its state, a bar for a send under way, a block per drop
    // waiting, its labels, and the box that answers to `target`.
    // It stands at `baseY` (a pad's top, set back from its rim) with its front
    // toward `frontZ`.
    void BuildDoor(const PeerView& peer, float x, float frontZ, float baseY, bool lit, const std::string& target, const std::string& detail,
        const DoorDrop& drop, const Palette& palette, const Signals& signals, const TextColors& textColors, LandGeometry& out, float now = 0);
}
