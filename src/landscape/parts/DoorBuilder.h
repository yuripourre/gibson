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

    // What an island says about itself, with no door and no plate on its edge: the
    // whole pad takes the drops, pairs and opens (it answers to its target). The
    // state, a send or an update under way, and what a drag over the pad would do
    // lie on the floor in front of the edge (a worker's own bar shows a job's
    // progress). While files are dragged over the pad a frame lights around its edge.
    // The pad is centered at (`x`, `z`), `padWidth` by `padDepth`, its top at `padHeight`.
    void BuildEdgeStrip(const PeerView& peer, float x, float z, float padWidth, float padDepth, float padHeight, bool lit, const DoorDrop& drop,
        const Signals& signals, const TextColors& textColors, LandGeometry& out, float now = 0);
}
