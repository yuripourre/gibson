#include "BuiltinParts.h"

#include "CircuitsPart.h"
#include "CommandGaugesPart.h"
#include "ContainersPart.h"
#include "CpuPart.h"
#include "LinksPart.h"
#include "MemoryPart.h"
#include "RiverPart.h"
#include "ServicesPart.h"
#include "SocketsPart.h"
#include "VideoPart.h"
#include "WallPart.h"

namespace Gibson
{
    BuiltinParts MakeBuiltinParts()
    {
        BuiltinParts built;
        auto& parts = built.parts;
        // Takes a part and remembers it when the landscape needs to reach it.
        auto add = [&parts](auto part, auto*& handle) {
            handle = part.get();
            parts.push_back(std::move(part));
        };
        add(std::make_unique<SkyPart>(), built.sky);
        add(std::make_unique<SymlinksPart>(), built.symlinks);
        // The peers' islands come first: the wires of the circuits end there.
        add(std::make_unique<PeersPart>(), built.peers);
        add(std::make_unique<AppsPart>(), built.apps);
        // Circuits hand the remote hosts on to the command gauges.
        parts.push_back(std::make_unique<CircuitsPart>());
        parts.push_back(std::make_unique<CommandGaugesPart>());
        parts.push_back(std::make_unique<CpuPart>());
        parts.push_back(std::make_unique<MemoryPart>());
        parts.push_back(std::make_unique<VideoPart>());
        parts.push_back(std::make_unique<SocketsPart>());
        parts.push_back(std::make_unique<ContainersPart>());
        parts.push_back(std::make_unique<ServicesPart>());
        add(std::make_unique<WebPart>(), built.web);
        parts.push_back(std::make_unique<RiverPart>());
        add(std::make_unique<LinksPart>(), built.links);
        parts.push_back(std::make_unique<WallPart>());
        add(std::make_unique<StocksPart>(), built.stocks);
        add(std::make_unique<NeighboursPart>(), built.neighbours);
        return built;
    }
}
