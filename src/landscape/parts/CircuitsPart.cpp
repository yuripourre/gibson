#include "CircuitsPart.h"

#include "Theme.h"

#include <map>
#include <set>

namespace Gibson
{
    void CircuitsPart::Update(const SystemSnapshot& snapshot, LandContext& context)
    {
        // Which command owns each socket.
        std::map<uint64_t, std::string> owners;
        for (const LandCommand& command : *context.commands)
        {
            for (uint64_t inode : command.state.sockets)
            {
                owners[inode] = command.mark.id;
            }
        }
        std::set<std::string> known;
        for (const Remote& remote : context.remotes)
        {
            known.insert(remote.address);
        }
        context.remotes = AggregateRemotes(snapshot.sockets, owners, MaxRemotes);
        context.flowPaths = FlowPaths(context.district, context.remotes, context.peerPlates, context.localPortPlaces);
        if (!context.firstSample && context.hasArea)
        {
            SpawnConnectionPulses(*context.pulses, context.district, context.remotes, known, snapshot, context.now, SignalsFor(context.dark),
                *context.random, context.peerWireAnchors, context.appWireOrigins, context.peerWirePaths, context.flowPaths);
        }
    }

    void CircuitsPart::Build(LandContext& context, LandGeometry& out) const
    {
        // The ports may have moved since the sample: the wires follow the plates as they stand now.
        const std::map<std::string, WirePath> flowPaths = FlowPaths(context.district, context.remotes, context.peerPlates, context.localPortPlaces);
        BuildCircuits(context.district, context.remotes, *context.pulses, context.dark, out, context.peerWireAnchors, context.appWireOrigins, context.peerWirePaths,
            flowPaths);
    }
}
