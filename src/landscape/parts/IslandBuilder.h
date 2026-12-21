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
    // A drag over the screen that shows pictures: whether the pointer is on it,
    // whether the drop would be taken, and what to say.
    struct ShowDrag
    {
        bool over{};
        bool welcome{};
        std::string hint;
    };

    // `links` off (low power mode) leaves its network interfaces out.
    // `dragging` lights the screen while a picture is held over it.
    // `preview`, when set, is a still of what that screen is showing, painted on its panel.
    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        bool dark, const ServiceCatalog* services, LandGeometry& out, const ModelRoam& roam = {}, const std::shared_ptr<const ModelMesh>& prismModel = nullptr,
        bool links = true, const ShowDrag& dragging = {}, const std::string& preview = {});

    // Where the plate of port number `index` of `count` stands on the island's front edge, for the island centered at `center`.
    // With the screen on that edge (`hasScreen`) the row keeps clear of it.
    // How many plates an island has room for.
    constexpr size_t IslandMaxPorts = 8;
    Vec3 IslandPortPlace(const Vec3& center, size_t index, size_t count, bool hasScreen);
    // Where the wires of connections whose port has no plate end (a computer with more ports than plates, or none told yet): a point on
    // the front edge, near the left corner, with nothing drawn there.
    Vec3 IslandPlugPlace(const Vec3& center);
}
