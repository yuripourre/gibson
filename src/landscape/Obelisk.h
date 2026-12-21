#pragma once

#include "LandParts.h"
#include "Peer.h"
#include "RoamingModel.h"
#include "ServiceCatalog.h"
#include "SystemMonitor.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    // What this computer's CPU prism answers to: a right-click opens its menu (CpuMenu).
    inline constexpr const char* CpuPrismUri = "gibson-cpu://self";

    // Listening ports shown at once.
    constexpr size_t MaxListening = 16;

    // What the obelisk shows, quantized so that jitter never redraws.
    struct ObeliskState
    {
        // Load per core and overall (0..1).
        std::vector<float> cores;
        float cpu{};
        // The package's temperature in whole steps (0 without a sensor).
        int celsius{};
        // The CPU stall level for Pressure (StallLevel).
        float stall{};
    };

    // 0 at 45 °C or below, 1 at 95 °C or above.
    float HeatOf(double celsius);

    // Where the CPU temperature tank stands: in the tank row, right beside the memory tank.
    Vec3 ThermometerPlace(const District& district);

    // The CPU temperature as a slim tank that fills and warms with `state.celsius` (HeatOf), with a red cap
    // at the top when nearly at the limit; empty grey without a sensor. Its hover card holds the exact `snapshot`.
    void BuildThermometer(const District& district, const ObeliskState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out);

    // The obelisk, the CPU: a stepped pyramid on a plinth, with a pillar per
    // core in an arc behind it that stands taller and hotter with load. The
    // pyramid glows with the package's heat (with the load when there is no
    // sensor), the plinth's rim reddens as tasks stall waiting for CPU. Its label shows the load and
    // temperature; the hover cards hold the exact `snapshot`.
    // `prismModel`, the model this computer chose (cpu-model), stands on the pyramid's apex.
    void BuildObelisk(const District& district, const ObeliskState& state, const SystemSnapshot& snapshot, bool dark, LandGeometry& out,
        const std::shared_ptr<const ModelMesh>& prismModel = nullptr);

    // A plate on a post per listening port, in a row along the pad's front,
    // with the port number painted on its face. `slots` are port
    // numbers by place (AssignSlots), empty where a place is free, so a port
    // keeps its place while others come and go. Ports in `exposed` (reachable
    // from other machines) are amber, the rest green.
    // A port the catalog knows (`services`), by its number or by the process
    // in `owners` that listens on it, also shows its picture over the plate.
    // `owners` (by port) say on the hover card who listens. A model that
    // roams (ServiceSpec::roams) walks as `roam` says.
    void BuildSockets(const District& district, const std::vector<std::string>& slots, const std::set<std::string>& exposed, bool dark,
        LandGeometry& out, const ServiceCatalog* services = nullptr, const std::map<std::string, ListenerOwner>& owners = {}, const ModelRoam& roam = {});

    // The service `port` stands for: by its number (and, when the service asks,
    // by the listener's command), else by who listens on it (its process, then
    // the user it runs as). Null when none, or no catalog.
    const ServiceSpec* PortService(const ServiceCatalog* services, int port, const ListenerOwner* listener);

    // Who listens on a port, for its hover card: "Opened by python3", or the
    // user when only that is known. Empty when nothing is.
    std::string HolderText(const ListenerOwner& owner);

    // One such plate for `port` at (px, pz) on a pad of height `padHeight`,
    // shared by this machine's row and the islands': green when listening on
    // this machine only, amber when exposed, stone and dim when `flags` has
    // only PortInstalled. A known service stands its model on a ledge over the
    // plate, or shows its picture there. `owner` (a computer's name) leads the
    // hover card. `listener`, who listens, ends it (HolderText); without a
    // service picture, its process's own icon (as an app's) stands there,
    // drawn once one is found for that name. A service whose model roams
    // walks it off the plate while it listens, as `roam` says (FigureWalk),
    // its hover card going with it.
    // Where the plate of the port in `slot` of the listening row stands on this computer's pad.
    Vec3 LocalPlatePlace(const District& district, size_t slot);
    void BuildPortPlate(float px, float pz, float padHeight, int port, uint8_t flags, const ServiceSpec* service, bool dark, const std::string& owner,
        LandGeometry& out, const ListenerOwner* listener = nullptr, const std::string& uri = {}, const ModelRoam& roam = {});
}
