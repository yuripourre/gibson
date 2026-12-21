#pragma once

#include "LandParts.h"
#include "Peer.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    // Files are dragged over an island: whether it is this one, and what it says.
    struct DoorDrop
    {
        bool dropping{};
        bool welcome{};
        std::string hint;
    };

    // The strip along the front edge of an island's pad, which has no door: the
    // whole pad takes the drops, pairs and opens (it answers to `target`). The
    // strip is lit in the state's color and carries the bar of a send or an
    // update under way and a block per drop waiting; the state, and what a drag
    // over the pad would do, lie on the floor in front of it. While files are
    // dragged over the pad a frame lights around its edge.
    // The pad is centered at (`x`, `z`), `padWidth` by `padDepth`, its top at `padHeight`.
    void BuildEdgeStrip(const PeerView& peer, float x, float z, float padWidth, float padDepth, float padHeight, bool lit, const DoorDrop& drop,
        const Signals& signals, const TextColors& textColors, LandGeometry& out, float now = 0);
}
