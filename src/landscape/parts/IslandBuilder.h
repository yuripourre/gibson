#pragma once

#include "LandParts.h"
#include "Peer.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    // How deep an island's pad is (its door stands at the front edge).
    constexpr float IslandPadDepth = 4.4f;

    // Where the island at a place stands: in a row behind the wall and the river.
    Vec3 IslandCenter(const District& district, size_t slot, float riverBack);
    // The z of the pad's front edge, where the door goes.
    float IslandFrontEdge(const Vec3& center);

    // The computer itself, standing on a pad: its CPU prism, memory block and
    // disk blocks like the ones of this machine, in stone while it is off or
    // has told nothing. All of it answers to the door's address (`target`).
    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        LandGeometry& out);
}
