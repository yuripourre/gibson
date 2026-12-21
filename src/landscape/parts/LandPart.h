#pragma once

#include "Circuits.h"
#include "CommandGauges.h"
#include "FigureWalk.h"
#include "LandParts.h"
#include "ServiceCatalog.h"
#include "SystemMonitor.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // What the parts share: where and when they are drawn, the latest
    // snapshot, and what one part hands on to others.
    struct LandContext
    {
        District district;
        bool dark{true};
        // A world to stand behind (inside a folder only the sky shows).
        bool hasArea{};
        // A weak computer: the services stay out of the scene.
        bool lowPower{};
        // The landscape's clock (s) and the wall clock (µs).
        float now{};
        int64_t wallUs{};
        // Null until the first snapshot.
        const SystemSnapshot* snapshot{};
        // The first snapshot: nothing is new yet, so nothing pulses.
        bool firstSample{true};
        Random* random{};
        // What a listening port is known as (Ollama...); may be null.
        const ServiceCatalog* services{};
        // The model on this computer's CPU prism (cpu-model), and on each
        // other computer's, by fingerprint, as it chose; none for a plain prism.
        std::shared_ptr<const ModelMesh> cpuModel;
        std::map<std::string, std::shared_ptr<const ModelMesh>> peerCpuModels;

        // Owned by the landscape; parts add pulses and read the commands.
        std::vector<Pulse>* pulses{};
        std::vector<LandCommand>* commands{};
        // Where the wandering figures are (owned by the landscape); null when they stand still.
        FigureWalkers* walkers{};
        // Whether the figures move at all now (they need frames then).
        bool FiguresMove() const { return walkers && ((walkers->Roaming() && walkers->AnyMobile()) || walkers->AnyAway()); }
        FigurePlacer Placer() const { return walkers ? walkers->Placer() : FigurePlacer{}; }

        // Handed on: the remote hosts (CircuitsPart), where the app that lost
        // the most memory stands (AppsPart), the river's far edge (RiverPart).
        std::vector<Remote> remotes;
        std::optional<Vec3> memoryLoss;
        float riverBack{};
        // Where each other Gibson computer stands, by its IP address, so the
        // wires to it end at its island (PeersPart).
        std::map<std::string, Vec3> peerWireAnchors;
        // The bus to each of them, by address: the one wire their traffic runs along.
        std::map<std::string, WirePath> peerWirePaths;
        // Shown apps that may own sockets (AppsPart), keyed by RunningApp.name.
        std::map<std::string, AppWireOrigin> appWireOrigins;
        // Where each other Gibson computer's port plates stand, by its address (PeersPart),
        // where this computer's own listening-port plates stand, by port (SocketsPart),
        // and the wire of each connection between them by FlowKey (CircuitsPart).
        std::map<std::string, PeerPlates> peerPlates;
        std::map<int, Vec3> localPortPlaces;
        std::map<std::string, WirePath> flowPaths;
    };

    // How much a part moves between samples.
    enum class Motion
    {
        // Still: no frames needed.
        None,
        // A lazy beat: a running command's pulse and its elapsed time.
        Slow,
        // A brisk beat: a busy worker's bob.
        Heartbeat,
        // Smooth (water, pulses, flashes).
        Smooth,
    };

    // One part of the landscape (the obelisk, the river, the apps...). Parts
    // run in order: Update on each snapshot, then Build into the geometry,
    // so a part may use what an earlier one left in the context.
    class LandPart
    {
    public:
        virtual ~LandPart() = default;
        // Quantizes what it shows from a new snapshot, so jitter never redraws.
        virtual void Update(const SystemSnapshot& snapshot, LandContext& context) = 0;
        // Adds its blocks, strips, labels and hover boxes.
        virtual void Build(LandContext& context, LandGeometry& out) const = 0;
        // Built only once there is a snapshot (most parts).
        virtual bool NeedsSnapshot() const { return true; }
        // Whether it needs frames, and how often.
        virtual Motion MotionAt(const LandContext&, float /*now*/) const { return Motion::None; }
        // Whether its geometry changes with time alone (so it is rebuilt every frame).
        virtual bool ChangesOverTime(const LandContext&, float /*now*/) const { return false; }
        // The landscape's clock moved back by `seconds`.
        virtual void Rebase(float) {}
    };
}
