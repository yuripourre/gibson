#pragma once

#include "LandParts.h"
#include "Peer.h"
#include "ServiceCatalog.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    // The z of the pad's front edge, where the door goes.
    float IslandFrontEdge(const Vec3& center);

    // The computer itself, standing on a pad: its CPU prism, memory block and
    // disk blocks like the ones of this machine, in stone while it is off or
    // has told nothing. All of it answers to the door's address (`target`).
    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        bool dark, const ServiceCatalog* services, LandGeometry& out);
}
