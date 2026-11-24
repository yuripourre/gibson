#pragma once

#include "LandParts.h"
#include "RoamingModel.h"
#include "Peer.h"
#include "ServiceCatalog.h"
#include "Station.h"
#include "Theme.h"

#include <string>

namespace Gibson
{
    // The z of the pad's front edge, where the door goes.
    float IslandFrontEdge(const Vec3& center);
    // Where the lamp post of the island's network interface `index` stands: in a
    // column along the pad's right side, past the disks, from the back to the front.
    Vec3 IslandLinkPlace(float x, float z, const StationScale& scale, size_t index);

    // The computer itself, standing on a pad: its CPU prism, memory block and
    // disk blocks like the ones of this machine, in stone while it is off or
    // has told nothing. All of it answers to the door's address (`target`).
    // A port's model that roams walks as `roam` says. `prismModel`, the model
    // the computer chose, stands on its CPU prism.
    // `links` off (low power mode) leaves its network interfaces out.
    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        bool dark, const ServiceCatalog* services, LandGeometry& out, const ModelRoam& roam = {}, const std::shared_ptr<const ModelMesh>& prismModel = nullptr,
        bool links = true);
}
